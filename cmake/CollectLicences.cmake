function(add_licence_text output title file)
  file(READ ${PROJECT_SOURCE_DIR}/${file} text)
  file(APPEND ${output}.new "\n\n======== ${title} ========\n\n${text}")
  set_property(DIRECTORY ${PROJECT_SOURCE_DIR} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/${file})
endfunction()

function(collect_licences output)
  file(READ ${PROJECT_SOURCE_DIR}/NOTICE notice)
  file(WRITE ${output}.new "${notice}
The ready-made program also contains parts of these, linked statically:
    GNU C Library, LGPL-2.1-or-later, https://www.gnu.org/software/libc/
    GCC runtime libraries, GPL-3.0 with the GCC Runtime Library Exception, https://gcc.gnu.org/
The source of Shake&Tune++ is at https://github.com/alexgubanow/shaketune-pp
")
  add_licence_text(${output} "fmt" third_party/fmt/LICENSE)
  add_licence_text(${output} "JSON for Modern C++" third_party/json/LICENSE)
  add_licence_text(${output} "CLI11" third_party/cli11/LICENSE)
  add_licence_text(${output} "pocketfft" third_party/pocketfft/LICENSE.md)
  add_licence_text(${output} "CPlotPlot" third_party/cplotplot/LICENSE)
  add_licence_text(${output} "miniz" third_party/cplotplot/third_party/miniz/LICENSE)
  add_licence_text(${output} "DejaVu fonts" third_party/cplotplot/third_party/dejavu/LICENSE)
  foreach(map viridis turbo romaO balance twilight)
    add_licence_text(${output} "Colour map ${map}"
      third_party/cplotplot/third_party/colormaps/LICENSE-${map}.txt)
  endforeach()
  add_licence_text(${output} "GNU General Public License" LICENSE)
  file(COPY_FILE ${output}.new ${output} ONLY_IF_DIFFERENT)
endfunction()
