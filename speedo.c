/*
 * speedo - prosty predkosciomierz GPS dla TomTom (OpenTom / navcore Linux)
 *
 * Okragla tarcza + wskazowka + duze cyfry km/h,
 * oraz liczniki TRIP (dzienny, resetowalny) i TOTAL (calkowity, trwaly).
 *
 * Cel: ARM OABI, glibc 2.3.2, kernel 2.4, ekran 480x272 16bpp (RGB565).
 * SDL 1.2 + SDL_ttf. Zrodlo GPS: NMEA z /var/run/gpspipe (demon gltt).
 *
 * Kompilacja: patrz .github/workflows/build.yml (cross-build w GitHub Actions).
 */

#include <SDL/SDL.h>
#include <SDL/SDL_ttf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/time.h>
#include <errno.h>

/* ---------------- Konfiguracja ---------------- */
#define SCR_W        480
#define SCR_H        272
#define SCR_BPP      16

#define GPS_PIPE     "/var/run/gpspipe"
#define DATADIR      "/mnt/sdcard/opentom"
#define TRIP_FILE    DATADIR "/speedo_trip"
#define TOTAL_FILE   DATADIR "/speedo_total"
#define FONT_PATH    DATADIR "/speedo.ttf"

#define MAX_KMH      180        /* zakres tarczy */
#define TICK_STEP    20         /* co ile km/h duza podzialka */
#define SWEEP_DEG    270.0      /* kat wychylenia tarczy */
#define START_DEG    225.0      /* kat dla predkosci 0 (0 km/h na dole-lewo) */

#define CX           240        /* srodek tarczy X */
#define CY           120        /* srodek tarczy Y */
#define RADIUS       112        /* promien tarczy */

#define MOVE_KMH     2.0        /* ponizej tej predkosci nie liczymy dystansu (szum GPS) */
#define SAVE_EVERY_MS 5000      /* jak czesto zapisywac liczniki */
#define FRAME_MS     120        /* ~8 FPS */

#define LAUNCH_KMH   3.0        /* prog startu pomiaru przyspieszenia */
#define STOP_KMH     2.0        /* ponizej = pojazd stoi (gotowy do nowego biegu) */
/* cele pomiaru przyspieszenia: 0-30, dalej co 20 km/h az do 200 */
static const int ACC_TGT[] = {30,50,70,90,110,130,150,170,190,200};
#define ACC_N ((int)(sizeof(ACC_TGT)/sizeof(ACC_TGT[0])))

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---------------- Stan ---------------- */
static SDL_Surface *scr = NULL;
static TTF_Font *font_big = NULL;   /* duze cyfry predkosci */
static TTF_Font *font_mid = NULL;   /* liczniki */
static TTF_Font *font_sml = NULL;   /* etykiety podzialki, km/h */

static double g_speed = 0.0;        /* biezaca predkosc km/h */
static int    g_fix   = 0;          /* 1 = jest fix GPS */
static double g_trip  = 0.0;        /* km */
static double g_total = 0.0;        /* km */

static int    g_sport = 0;          /* 0 = licznik, 1 = tryb sportowy */
static int    g_seq   = 0;          /* licznik probek GPS (do interpolacji) */
static double g_acc_t[ACC_N];       /* czasy [s] do kolejnych celow; <0 = brak */
static int    g_run   = 0;          /* 1 = trwa pomiar przyspieszenia */
static long   g_launch_ms = 0;      /* moment startu biegu (ms) */

/* ---------------- Kolory (RGB) ---------------- */
static Uint32 C_BG, C_DIAL, C_RING, C_TICK, C_TICKMAJ, C_TEXT, C_DIM,
              C_NEEDLE, C_HUB, C_TRIP, C_TOTAL, C_WARN;

static Uint32 rgb(int r, int g, int b){ return SDL_MapRGB(scr->format, r, g, b); }

/* ---------------- Rysowanie (16bpp) ---------------- */
static inline void putpx(int x, int y, Uint32 c){
    if(x < 0 || y < 0 || x >= SCR_W || y >= SCR_H) return;
    Uint16 *p = (Uint16*)((Uint8*)scr->pixels + y*scr->pitch + x*2);
    *p = (Uint16)c;
}

static void hline(int x0, int x1, int y, Uint32 c){
    if(x0 > x1){ int t=x0; x0=x1; x1=t; }
    for(int x=x0; x<=x1; x++) putpx(x,y,c);
}

static void fill_circle(int cx, int cy, int r, Uint32 c){
    for(int dy=-r; dy<=r; dy++){
        int dx = (int)(sqrt((double)(r*r - dy*dy)) + 0.5);
        hline(cx-dx, cx+dx, cy+dy, c);
    }
}

/* pierscien (grubosc t) */
static void ring(int cx, int cy, int r, int t, Uint32 c){
    for(double a=0; a<360.0; a+=0.4){
        double rad = a*M_PI/180.0;
        double ca=cos(rad), sa=sin(rad);
        for(int k=0;k<t;k++){
            int rr=r-k;
            putpx((int)(cx+rr*ca+0.5),(int)(cy-rr*sa+0.5), c);
        }
    }
}

static void draw_line(int x0,int y0,int x1,int y1,Uint32 c){
    int dx=abs(x1-x0), sx=x0<x1?1:-1;
    int dy=-abs(y1-y0), sy=y0<y1?1:-1;
    int err=dx+dy, e2;
    for(;;){
        putpx(x0,y0,c);
        if(x0==x1 && y0==y1) break;
        e2=2*err;
        if(e2>=dy){ err+=dy; x0+=sx; }
        if(e2<=dx){ err+=dx; y0+=sy; }
    }
}

/* wypelniony trojkat (scanline) */
static void fill_tri(int x0,int y0,int x1,int y1,int x2,int y2,Uint32 c){
    /* sortuj po y */
    if(y0>y1){int t=x0;x0=x1;x1=t;t=y0;y0=y1;y1=t;}
    if(y0>y2){int t=x0;x0=x2;x2=t;t=y0;y0=y2;y2=t;}
    if(y1>y2){int t=x1;x1=x2;x2=t;t=y1;y1=y2;y2=t;}
    if(y2==y0) return;
    for(int y=y0; y<=y2; y++){
        double xa, xb;
        /* krawedz dluga 0->2 */
        xa = x0 + (double)(x2-x0)*(y-y0)/(double)(y2-y0);
        if(y < y1){
            if(y1==y0) xb=x1; else xb = x0 + (double)(x1-x0)*(y-y0)/(double)(y1-y0);
        } else {
            if(y2==y1) xb=x1; else xb = x1 + (double)(x2-x1)*(y-y1)/(double)(y2-y1);
        }
        hline((int)(xa+0.5),(int)(xb+0.5),y,c);
    }
}

static void blit_text(TTF_Font *f, const char *s, int cx, int cy, Uint32 rgbcol, int center){
    if(!f || !s || !*s) return;
    SDL_Color col;
    col.r = (rgbcol>>16)&0xff; col.g=(rgbcol>>8)&0xff; col.b=rgbcol&0xff; col.unused=0;
    SDL_Surface *t = TTF_RenderUTF8_Blended(f, s, col);
    if(!t) return;
    SDL_Rect d;
    if(center){ d.x = cx - t->w/2; d.y = cy - t->h/2; }
    else      { d.x = cx; d.y = cy; }
    SDL_BlitSurface(t, NULL, scr, &d);
    SDL_FreeSurface(t);
}

/* kat (stopnie, math) dla danej predkosci */
static double speed_angle(double v){
    if(v<0) v=0; if(v>MAX_KMH) v=MAX_KMH;
    return START_DEG - (v/(double)MAX_KMH)*SWEEP_DEG;
}

static void draw_dial(void){
    /* tlo tarczy */
    fill_circle(CX, CY, RADIUS, C_DIAL);
    ring(CX, CY, RADIUS, 3, C_RING);

    /* podzialki + etykiety */
    for(int v=0; v<=MAX_KMH; v+=TICK_STEP){
        double rad = speed_angle(v)*M_PI/180.0;
        double ca=cos(rad), sa=sin(rad);
        int ox=(int)(CX+(RADIUS-4)*ca+0.5), oy=(int)(CY-(RADIUS-4)*sa+0.5);
        int ix=(int)(CX+(RADIUS-18)*ca+0.5), iy=(int)(CY-(RADIUS-18)*sa+0.5);
        Uint32 tc = (v>=120)? C_WARN : C_TICKMAJ;
        draw_line(ox,oy,ix,iy,tc);
        /* druga linia obok dla grubosci */
        draw_line(ox+1,oy,ix+1,iy,tc);
        /* etykieta */
        char lab[8]; sprintf(lab,"%d",v);
        int lx=(int)(CX+(RADIUS-34)*ca+0.5), ly=(int)(CY-(RADIUS-34)*sa+0.5);
        blit_text(font_sml, lab, lx, ly, C_DIM, 1);
    }
    /* male podzialki co TICK_STEP/2 */
    for(int v=TICK_STEP/2; v<=MAX_KMH; v+=TICK_STEP){
        double rad = speed_angle(v)*M_PI/180.0;
        double ca=cos(rad), sa=sin(rad);
        int ox=(int)(CX+(RADIUS-4)*ca+0.5), oy=(int)(CY-(RADIUS-4)*sa+0.5);
        int ix=(int)(CX+(RADIUS-11)*ca+0.5), iy=(int)(CY-(RADIUS-11)*sa+0.5);
        draw_line(ox,oy,ix,iy,C_TICK);
    }
}

static void draw_needle(double v){
    double rad = speed_angle(v)*M_PI/180.0;
    double ca=cos(rad), sa=sin(rad);
    /* czubek */
    int tx=(int)(CX+(RADIUS-24)*ca+0.5), ty=(int)(CY-(RADIUS-24)*sa+0.5);
    /* podstawa - prostopadle do kierunku */
    double prad = rad + M_PI/2.0;
    double pca=cos(prad), psa=sin(prad);
    int bx1=(int)(CX+6*pca+0.5), by1=(int)(CY-6*psa+0.5);
    int bx2=(int)(CX-6*pca+0.5), by2=(int)(CY+6*psa+0.5);
    fill_tri(tx,ty,bx1,by1,bx2,by2,C_NEEDLE);
    /* przeciwwaga */
    int cx2=(int)(CX-26*ca+0.5), cy2=(int)(CY+26*sa+0.5);
    fill_tri(cx2,cy2,bx1,by1,bx2,by2,C_NEEDLE);
    /* piasta */
    fill_circle(CX,CY,8,C_HUB);
    fill_circle(CX,CY,4,C_NEEDLE);
}

/* aktualizacja pomiaru przyspieszenia miedzy dwiema probkami GPS (interpolacja) */
static void accel_update(double v0, long t0, double v1, long t1){
    int i;
    if(!g_sport) return;
    if(t1 <= t0) return;
    if(v1 < STOP_KMH) g_run = 0;                  /* pojazd stoi -> gotowy do nowego biegu */
    if(!g_run && v0 < LAUNCH_KMH && v1 >= LAUNCH_KMH){
        double f = (LAUNCH_KMH - v0)/(v1 - v0);    /* ruszenie: start pomiaru */
        g_launch_ms = t0 + (long)(f*(t1 - t0));
        for(i=0;i<ACC_N;i++) g_acc_t[i] = -1.0;
        g_run = 1;
    }
    if(g_run){
        for(i=0;i<ACC_N;i++){
            double tgt = (double)ACC_TGT[i];
            if(g_acc_t[i] < 0 && v0 < tgt && v1 >= tgt){
                double f = (tgt - v0)/(v1 - v0);
                long tc = t0 + (long)(f*(t1 - t0));
                g_acc_t[i] = (tc - g_launch_ms)/1000.0;
            }
        }
    }
}

static void render_speedo(void){
    if(SDL_MUSTLOCK(scr)) SDL_LockSurface(scr);
    draw_dial();
    draw_needle(g_fix ? g_speed : 0.0);
    if(SDL_MUSTLOCK(scr)) SDL_UnlockSurface(scr);

    /* duze cyfry predkosci (ponizej srodka, by nie kolidowac z piasta) */
    char buf[16];
    if(g_fix) sprintf(buf, "%d", (int)(g_speed+0.5));
    else      strcpy(buf, "--");
    blit_text(font_big, buf, CX, CY+58, C_TEXT, 1);
    blit_text(font_sml, "km/h", CX, CY+92, C_DIM, 1);

    /* liczniki */
    char t1[48], t2[48];
    sprintf(t1, "TRIP  %.1f km", g_trip);
    sprintf(t2, "TOTAL %.0f km", g_total);
    blit_text(font_mid, t1, 8, SCR_H-26, C_TRIP, 0);
    {
        SDL_Color col; col.r=(C_TOTAL>>16)&0xff; col.g=(C_TOTAL>>8)&0xff; col.b=C_TOTAL&0xff; col.unused=0;
        SDL_Surface *tmp = TTF_RenderUTF8_Blended(font_mid, t2, col);
        if(tmp){ SDL_Rect d; d.x=SCR_W-8-tmp->w; d.y=SCR_H-26; SDL_BlitSurface(tmp,NULL,scr,&d); SDL_FreeSurface(tmp); }
    }
    /* podpowiedzi rogow */
    blit_text(font_sml, "SPORT", 6, 4, C_DIM, 0);
    blit_text(font_sml, "MENU", SCR_W-42, 4, C_DIM, 0);
    if(!g_fix) blit_text(font_sml, "czekam na GPS...", CX, CY-RADIUS-4, C_WARN, 1);
}

static void render_sport(void){
    int i;
    blit_text(font_sml, "LICZNIK", 6, 4, C_DIM, 0);
    blit_text(font_sml, "MENU", SCR_W-42, 4, C_DIM, 0);
    blit_text(font_mid, "PRZYSPIESZENIE 0-200", CX, 26, C_TEXT, 1);

    char b[24];
    if(g_fix) sprintf(b, "%d km/h", (int)(g_speed+0.5)); else strcpy(b, "-- km/h");
    blit_text(font_sml, b, CX, 46, C_DIM, 1);
    blit_text(font_sml, g_run ? "POMIAR..." : "GOTOWY", CX, 60, g_run ? C_TRIP : C_WARN, 1);

    for(i=0;i<ACC_N;i++){
        int lx  = (i<5)? 16  : 252;
        int vx  = (i<5)? 118 : 354;
        int row = (i<5)? i : i-5;
        int y   = 78 + row*38;
        char lab[16], val[16];
        sprintf(lab, "0-%d", ACC_TGT[i]);
        blit_text(font_mid, lab, lx, y, C_DIM, 0);
        if(g_acc_t[i] >= 0){ sprintf(val, "%.1f s", g_acc_t[i]); blit_text(font_mid, val, vx, y, C_TEXT, 0); }
        else                blit_text(font_mid, "--", vx, y, C_DIM, 0);
    }
    blit_text(font_sml, "RESET", 6, SCR_H-18, C_DIM, 0);
}

static void render(void){
    SDL_FillRect(scr, NULL, C_BG);
    if(g_sport) render_sport();
    else        render_speedo();
    SDL_Flip(scr);
}

/* ---------------- GPS / NMEA ---------------- */
static int gps_fd = -1;

static void gps_open(void){
    gps_fd = open(GPS_PIPE, O_RDONLY | O_NONBLOCK);
}

/* parsuj jedno zdanie NMEA; aktualizuj g_speed/g_fix */
static void nmea_line(char *s){
    if(strncmp(s, "$GPRMC", 6)==0 || strncmp(s, "$GNRMC",6)==0){
        /* pola: ,time,status,lat,NS,lon,EW,spd(kn),course,date */
        char *tok, *save=NULL; int i=0; double kn=-1; int valid=0;
        for(tok=strtok_r(s, ",", &save); tok; tok=strtok_r(NULL, ",", &save), i++){
            if(i==2) valid = (tok[0]=='A');
            else if(i==7){ if(*tok) kn = atof(tok); }
        }
        g_fix = valid;
        if(valid && kn>=0) g_speed = kn*1.852;
        else if(!valid) g_speed = 0;
        g_seq++;
    } else if(strncmp(s, "$GPVTG",6)==0 || strncmp(s,"$GNVTG",6)==0){
        /* ...,track,T,,M,spd_kn,N,spd_km,K,mode */
        char *tok, *save=NULL; int i=0;
        for(tok=strtok_r(s, ",", &save); tok; tok=strtok_r(NULL, ",", &save), i++){
            if(i==7 && *tok){ double km=atof(tok); if(g_fix) g_speed=km; }
        }
        g_seq++;
    }
}

static void gps_read(void){
    static char buf[2048]; static int len=0;
    if(gps_fd < 0){ gps_open(); if(gps_fd<0) return; }
    char tmp[512]; int n;
    while((n = read(gps_fd, tmp, sizeof(tmp))) > 0){
        for(int k=0;k<n;k++){
            char ch=tmp[k];
            if(ch=='\n' || ch=='\r'){
                if(len>0){ buf[len]=0; nmea_line(buf); len=0; }
            } else if(len < (int)sizeof(buf)-1){
                buf[len++]=ch;
            }
        }
    }
    if(n==0){ /* EOF na pliku - zamknij, otworzymy ponownie */ close(gps_fd); gps_fd=-1; }
}

/* ---------------- Trwale liczniki ---------------- */
static double load_d(const char *path){
    FILE *f=fopen(path,"r"); if(!f) return 0.0;
    double v=0; if(fscanf(f,"%lf",&v)!=1) v=0; fclose(f); return v;
}
static void save_d(const char *path, double v){
    FILE *f=fopen(path,"w"); if(!f) return; fprintf(f,"%.3f\n",v); fclose(f);
}

static long now_ms(void){
    struct timeval tv; gettimeofday(&tv,NULL);
    return (long)tv.tv_sec*1000 + tv.tv_usec/1000;
}

/* ---------------- Main ---------------- */
int main(int argc, char **argv){
    (void)argc;(void)argv;
    if(SDL_Init(SDL_INIT_VIDEO) < 0){ fprintf(stderr,"SDL_Init: %s\n",SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    scr = SDL_SetVideoMode(SCR_W, SCR_H, SCR_BPP, SDL_SWSURFACE | SDL_FULLSCREEN);
    if(!scr) scr = SDL_SetVideoMode(SCR_W, SCR_H, SCR_BPP, SDL_SWSURFACE);  /* fallback */
    if(!scr){ fprintf(stderr,"SetVideoMode: %s\n",SDL_GetError()); SDL_Quit(); return 1; }
    if(TTF_Init() < 0){ fprintf(stderr,"TTF_Init: %s\n",TTF_GetError()); }

    font_big = TTF_OpenFont(FONT_PATH, 96);
    font_mid = TTF_OpenFont(FONT_PATH, 20);
    font_sml = TTF_OpenFont(FONT_PATH, 14);
    if(!font_big) fprintf(stderr,"Font %s: %s\n", FONT_PATH, TTF_GetError());

    C_BG=rgb(16,20,24); C_DIAL=rgb(10,13,16); C_RING=rgb(70,90,110);
    C_TICK=rgb(120,140,160); C_TICKMAJ=rgb(220,230,240); C_TEXT=rgb(255,255,255);
    C_DIM=rgb(150,175,200); C_NEEDLE=rgb(255,59,48); C_HUB=rgb(40,48,56);
    C_TRIP=rgb(141,182,0); C_TOTAL=rgb(255,208,0); C_WARN=rgb(255,149,0);

    g_trip  = load_d(TRIP_FILE);
    g_total = load_d(TOTAL_FILE);
    { int i; for(i=0;i<ACC_N;i++) g_acc_t[i] = -1.0; }

    gps_open();
    long last = now_ms();
    long last_save = last;
    int running = 1;

    while(running){
        SDL_Event ev;
        while(SDL_PollEvent(&ev)){
            if(ev.type == SDL_QUIT) running=0;
            else if(ev.type == SDL_MOUSEBUTTONDOWN){
                int bx=ev.button.x, by=ev.button.y;
                if(by < SCR_H/4 && bx > SCR_W*3/4){          /* prawy-gorny rog: wyjscie do menu */
                    running = 0;
                } else if(by < SCR_H/4 && bx < SCR_W/4){     /* lewy-gorny rog: przelacz tryb */
                    g_sport = !g_sport;
                } else if(by > SCR_H*3/4 && bx < SCR_W/4){   /* lewy-dolny rog: reset */
                    if(g_sport){ int i; for(i=0;i<ACC_N;i++) g_acc_t[i]=-1.0; g_run=0; }
                    else { g_trip = 0.0; save_d(TRIP_FILE, g_trip); }
                }
            } else if(ev.type == SDL_KEYDOWN){
                int k = ev.key.keysym.sym;
                if(k==SDLK_ESCAPE || k==SDLK_q) running=0;
                else if(k==SDLK_s) g_sport = !g_sport;
            }
        }

        gps_read();

        long t = now_ms();

        /* nowa probka GPS? -> pomiar przyspieszenia z interpolacja miedzy probkami */
        {
            static double a_prev_v = 0.0; static long a_prev_t = 0;
            static int a_last_seq = -1, a_init = 0;
            double cur_v = g_fix ? g_speed : 0.0;
            if(!a_init){ a_prev_v=cur_v; a_prev_t=t; a_last_seq=g_seq; a_init=1; }
            if(g_seq != a_last_seq){
                accel_update(a_prev_v, a_prev_t, cur_v, t);
                a_prev_v = cur_v; a_prev_t = t; a_last_seq = g_seq;
            }
        }

        double dt_h = (t - last)/3600000.0;   /* godziny */
        last = t;
        if(g_fix && g_speed > MOVE_KMH && dt_h > 0 && dt_h < 0.01){
            double d = g_speed * dt_h;         /* km */
            g_trip += d; g_total += d;
        }

        if(t - last_save > SAVE_EVERY_MS){
            save_d(TRIP_FILE, g_trip);
            save_d(TOTAL_FILE, g_total);
            last_save = t;
        }

        render();
        SDL_Delay(FRAME_MS);
    }

    save_d(TRIP_FILE, g_trip);
    save_d(TOTAL_FILE, g_total);
    if(font_big) TTF_CloseFont(font_big);
    if(font_mid) TTF_CloseFont(font_mid);
    if(font_sml) TTF_CloseFont(font_sml);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
