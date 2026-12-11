.. SPDX-License-Identifier: GPL-3.0-only

   This file is part of Cly
   Copyright (C) 2017-2026 Grégor Boirie <gregor.boirie@free.fr>

TODO
####

#. fix assertion::
   
   toor@ComEth:/ic-plane/planes/plane/vlan>  cd state/$
   cannot parse: 'state/$': invalid expression argument character '$'.
   {assert} cly:/home/grb/devel/icsw/src/cly/src/expr.c:382:cly_expr_blk_fini:'!(block)->line || (*(block)->line != '\0')' failed
   Aborted

#. set command

   #. fix completion for multiple attributes
   #. bits schema leaves support
   #. listleaf schema leaves support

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

#. remove useless mandatory argument from cly_dir_work_create_arg() and
   cly_dir_work_createn_add_arg() ?
