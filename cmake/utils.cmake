include_guard(GLOBAL)

function(get_all_targets_recursive targets dir)
  # Ensure we work with absolute paths for robustness,
  # even if relative path is passed
  get_filename_component(abs_dir "${dir}" ABSOLUTE)

  get_property(subdirs DIRECTORY "${abs_dir}" PROPERTY SUBDIRECTORIES)

  foreach(subdir ${subdirs})
    unset(_sub_targets)
    get_all_targets_recursive(_sub_targets "${subdir}")
    list(APPEND ${targets} ${_sub_targets})
  endforeach()

  get_property(
    current_targets
    DIRECTORY "${abs_dir}"
    PROPERTY BUILDSYSTEM_TARGETS)
  list(APPEND ${targets} ${current_targets})
  set(${targets} ${${targets}} PARENT_SCOPE)
endfunction()

function(add_include_directories_to_targets)
  cmake_parse_arguments(ARG "" "" "TARGETS;INCLUDES" ${ARGN})

  foreach(target_item ${ARG_TARGETS})
    if(TARGET ${target_item})
      get_target_property(_type ${target_item} TYPE)
      # Interface libraries do not support PRIVATE include directories
      if(NOT _type STREQUAL "INTERFACE_LIBRARY")
        target_include_directories(${target_item} PRIVATE ${ARG_INCLUDES})
      endif()
    endif()
  endforeach()
endfunction()

function(add_dependencies_to_targets)
  cmake_parse_arguments(ARG "" "" "TARGETS;DEPENDS" ${ARGN})

  foreach(target_item ${ARG_TARGETS})
    if(TARGET ${target_item})
      # Check if target is imported (cannot modify imported targets)
      get_target_property(_imported ${target_item} IMPORTED)
      if(NOT _imported)
        add_dependencies(${target_item} ${ARG_DEPENDS})
      endif()
    endif()
  endforeach()
endfunction()

function(check_min_ndk_version min_ndk_version)
  if(NOT ANDROID)
    return()
  endif()

  # CMAKE_ANDROID_NDK_VERSION is a read-only CMake variable (added in 3.20)
  # that reports the detected Android NDK version number
  # when cross-compiling for Android with NDK 11 or newer.
  set(current_ndk_version ${CMAKE_ANDROID_NDK_VERSION})
  if(NOT current_ndk_version AND ANDROID_NDK_REVISION)
    # ANDROID_NDK_REVISION is set by the NDK toolchain file
    # to "major.minor.build" (e.g. "27.3.13750724" for r27d).
    set(current_ndk_version ${ANDROID_NDK_REVISION})
  endif()

  if(NOT current_ndk_version)
    message(WARNING "Android NDK version is not detected, continue...")
  elseif(current_ndk_version VERSION_LESS min_ndk_version)
    message(
      FATAL_ERROR
        "Android NDK version '${current_ndk_version}' is too old, "
        "minimum required is '${min_ndk_version}'.")
  else()
    message(STATUS "Android NDK version: ${current_ndk_version}")
  endif()
endfunction()
