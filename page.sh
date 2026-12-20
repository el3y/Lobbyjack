#!/bin/sh
# Turns source/page.html into a C string.
sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$/\\n"/' "$(dirname "$0")/source/page.html" > "$(dirname "$0")/include/page.h"
