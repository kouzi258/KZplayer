#----------------------------------------------------------------
# Generated CMake target import file for configuration "Debug".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "mylog::mylog" for configuration "Debug"
set_property(TARGET mylog::mylog APPEND PROPERTY IMPORTED_CONFIGURATIONS DEBUG)
set_target_properties(mylog::mylog PROPERTIES
  IMPORTED_IMPLIB_DEBUG "${_IMPORT_PREFIX}/lib/mylog.lib"
  IMPORTED_LOCATION_DEBUG "${_IMPORT_PREFIX}/bin/mylog.dll"
  )

list(APPEND _cmake_import_check_targets mylog::mylog )
list(APPEND _cmake_import_check_files_for_mylog::mylog "${_IMPORT_PREFIX}/lib/mylog.lib" "${_IMPORT_PREFIX}/bin/mylog.dll" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
