#! /bin/sh
# Launcher deski rozdzielczej na TomTomie (OpenTom).
export DIST=/mnt/sdcard/opentom
export HOME=$DIST
export LD_LIBRARY_PATH=$DIST/lib
export PATH=$DIST/bin:/bin:/usr/bin:$PATH

# dotyk (tslib) - te same ustawienia co Navit
export TSLIB_CONSOLEDEVICE=none
export TSLIB_FBDEVICE=/dev/fb
export TSLIB_TSDEVICE=/dev/input/event0
export TSLIB_CONFFILE=$DIST/etc/ts.conf
export TSLIB_PLUGINDIR=$DIST/lib/ts
export TSLIB_CALIBFILE=$DIST/etc/pointercal

# SDL rysuje przez nano-X (tak jak Navit na tym sprzecie)
export SDL_VIDEODRIVER=nanox

# GPS: demon gltt czyta /dev/gps i podaje NMEA do /var/run/gpspipe
if [ -z "$(pidof gltt)" ]; then
  rc.gltt start 2>/dev/null
  sleep 2
fi

cd $DIST
exec $DIST/bin/speedo >$DIST/logs/speedo.log 2>&1
