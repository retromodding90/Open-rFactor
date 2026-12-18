# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
# The HUD widgets shipped with the program (port choice ~HUD Widgets; game/hudwidgets.h) and the port's own fonts,
# shared by the PC's build and the Vita's.
#   RFV_WIDGET_FILES  pairs: the source file, its path under the widgets' folder ("delta/main.lua"): every file of the
#                     repository's widgets/ when it is there. The PC puts them in dist/rfpc/Mods/Widgets, which
#                     Open-rFactor's installer puts into the copy's Mods\Widgets, never into its rfpc folder
#                     (docs/MODDING_WIDGETS.md, "A widget's folder"); the Vita in its VPK's app0:widgets.
#   RFV_FONT_FILES    pairs: the source file, its path under the port's fonts/ ("IBMPlexSans-Medium.ttf"): the widgets'
#                     panel's font, IBM Plex Sans Medium, and its licence, the files the theme "desk" fetches
#                     (cmake/themes.cmake, included before this file: no second download); fonts/ beside rfpc.exe, the
#                     VPK's app0:fonts (plat_fonts_dir). Not a widget: the port's interface.
get_filename_component(_rfv_widgets_repo "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(RFV_WIDGET_FILES)
if(IS_DIRECTORY "${_rfv_widgets_repo}/widgets")
  file(GLOB_RECURSE _files RELATIVE "${_rfv_widgets_repo}/widgets" CONFIGURE_DEPENDS "${_rfv_widgets_repo}/widgets/*")
  list(SORT _files)
  foreach(_f IN LISTS _files)
    list(APPEND RFV_WIDGET_FILES "${_rfv_widgets_repo}/widgets/${_f}" "${_f}")
  endforeach()
endif()
set(RFV_FONT_FILES)
foreach(_font IN ITEMS IBMPlexSans-Medium.ttf IBMPlex-OFL.txt)
  list(FIND RFV_THEME_FILES "desk/fonts/${_font}" _at)
  if(_at LESS 1)
    message(FATAL_ERROR "cmake/widgets.cmake: the widgets' panel takes ${_font} from the theme desk (its FONTS.txt)")
  endif()
  math(EXPR _at "${_at} - 1")
  list(GET RFV_THEME_FILES ${_at} _src)
  list(APPEND RFV_FONT_FILES "${_src}" "${_font}")
endforeach()
