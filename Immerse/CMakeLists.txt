set(MAPD_WEBSERVER_URL "${MAPD_WEBSERVER_BASE_URL}${CMAKE_HOST_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}-omnisci_web_server.tar.gz" CACHE STRING "URL to download web server binary")
include(ExternalProject)
externalproject_add(web-server
  URL ${MAPD_WEBSERVER_URL}
  PREFIX external
  CONFIGURE_COMMAND ${CMAKE_COMMAND} -E rename omnisci_web_server heavy_web_server
  BUILD_COMMAND strip heavy_web_server || true
  INSTALL_COMMAND ""
  LOG_DOWNLOAD on
  BUILD_IN_SOURCE on
  )
externalproject_get_property(web-server source_dir)
install(PROGRAMS ${source_dir}/heavy_web_server DESTINATION "bin")
add_custom_command(TARGET web-server COMMAND ${CMAKE_COMMAND} -E copy_directory ${source_dir} "${CMAKE_BINARY_DIR}/bin/")
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_BINARY_DIR}/bin/heavy_web_server)
set(ADDITIONAL_MAKE_CLEAN_FILES ${ADDITIONAL_MAKE_CLEAN_FILES} PARENT_SCOPE)

# Cleans the web server so that the next build forces a rebuild
externalproject_get_property(web-server prefix)
add_custom_target(clean-web-server
  COMMAND ${CMAKE_COMMAND} -E remove_directory "${prefix}"
  )
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${prefix})

add_dependencies(clean-all clean-web-server)
