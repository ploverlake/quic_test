# Helper function to get all targets recursively
function (get_all_targets_recursive targets dir)
  # Ensure we work with absolute paths for robustness,
  # even if relative path is passed
  get_filename_component(abs_dir "${dir}" ABSOLUTE)

  get_property(
    subdirs
    DIRECTORY "${abs_dir}"
    PROPERTY SUBDIRECTORIES
  )

  foreach (subdir ${subdirs})
    unset(_sub_targets)
    get_all_targets_recursive(_sub_targets "${subdir}")
    list(APPEND ${targets} ${_sub_targets})
  endforeach ()

  get_property(
    current_targets
    DIRECTORY "${abs_dir}"
    PROPERTY BUILDSYSTEM_TARGETS
  )
  list(APPEND ${targets} ${current_targets})
  set(${targets}
      ${${targets}}
      PARENT_SCOPE
  )
endfunction ()

# Helper function to add include directory to multiple targets
function (add_include_directories_to_targets)
  cmake_parse_arguments(ARG "" "" "TARGETS;INCLUDES" ${ARGN})

  foreach (target_item ${ARG_TARGETS})
    if (TARGET ${target_item})
      get_target_property(_type ${target_item} TYPE)
      # Interface libraries do not support PRIVATE include directories
      if (NOT _type STREQUAL "INTERFACE_LIBRARY")
        target_include_directories(${target_item} PRIVATE ${ARG_INCLUDES})
      endif ()
    endif ()
  endforeach ()
endfunction ()

# Helper function to add dependencies to multiple targets
function (add_dependencies_to_targets)
  cmake_parse_arguments(ARG "" "" "TARGETS;DEPENDS" ${ARGN})

  foreach (target_item ${ARG_TARGETS})
    if (TARGET ${target_item})
      # Check if target is imported (cannot modify imported targets)
      get_target_property(_imported ${target_item} IMPORTED)
      if (NOT _imported)
        add_dependencies(${target_item} ${ARG_DEPENDS})
      endif ()
    endif ()
  endforeach ()
endfunction ()
