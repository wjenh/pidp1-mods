#!/bin/bash
#
# Give the hardware panel driver its privileges: setuid for the GPIO pins, and the
# option of running as a real-time thread. Run it once after building newpanel.
#
# The paths follow the script, so a checkout works wherever it lives; PIDP1_ROOT
# names the tree for the cases where the script has been moved somewhere else.

here="${PIDP1_ROOT:-$(dirname "$(readlink -f "$0")")}"

sudo chmod +s "$here/newpanel"
sudo setcap cap_sys_nice+ep "$here/newpanel"
