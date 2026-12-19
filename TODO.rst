.. SPDX-License-Identifier: GPL-3.0-only

   This file is part of Cly
   Copyright (C) 2017-2026 Grégor Boirie <gregor.boirie@free.fr>

TODO
####

#. set/add commands

   * fix completion for multiple attributes
   * listleaf schema leaves support
   * make sure that all generated completion matches of identities are derived
     from all the identityref's base identities !

#. Complete choice support

#. enhance completion support

   #. rationalize completion character handling
   #. enhance directory completion logic: disable completion when a single
      argument is expected and one directory has already been completed in
      the current command line.

#. enhance list support

    #. add command support
    #. del command support
    #. add list entry selection argument support

#. command line options

   #. enable / disable libyang cly presentation layer plugin

#. tabular view:

   #. listleaf schema leaves support
   #. header repeat when not paged
   #. render human readable informations
   #. model data groups ?
   #. add option to render default values

#. command tree browsing

   #. make commands callable from any node in tree
   #. support libyang cly presentation layer plugin

#. show edition mode marker within prompt

#. user / group nacm privileges support

#. refine / fix process handling:

   #. fix SIGTSTP signal handling
   #. inhibit SIGTSTP when in "login shell mode" ?
   #. backgroup process support ?
   #. process session support ?

#. testing

   #. fuzz
   #. valgrind
   #. gcc sanitization

#. documentation

#. help support

#. UART window resize handling

#. datastore locking

#. rpc

#. datastore locking

#. ask wether to exit / quit when editon state is dirty (see get_y_or_n() in
   <readline>/complete.c)

#. rationalize internal layers error code / string handling

Notes
#####

cd /ieee802-dot1q-bridge/bridges/bridge/
add sw0 bridge-type=ieee802-dot1q-bridge:customer-vlan-bridge address=02-42-00-92-cc-d4

cd /ieee802-dot1q-bridge/bridges/bridge/component/
add sw0 sw0-comp type=ieee802-dot1q-bridge:c-vlan-component

cd /ietf-interfaces/interfaces/interface/bridge-port/
add sw0-prt0 bridge-name=sw0 component-name=sw0-comp
