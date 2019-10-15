set(MAPD_WEBSERVER_URL "${MAPD_WEBSERVER_BASE_URL}${CMAKE_HOST_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}-omnisci_web_server.tar.gz" CACHE STRING "URL to download web server binary")
include(ExternalProject)
externalproject_add(webserver
  URL ${MAPD_WEBSERVER_URL}
  PREFIX external
  CONFIGURE_COMMAND ""
  UPDATE_COMMAND ""
  BUILD_COMMAND strip omnisci_web_server || true
  INSTALL_COMMAND ""
  LOG_DOWNLOAD on
  BUILD_IN_SOURCE on
  )
externalproject_get_property(webserver source_dir)
install(PROGRAMS ${source_dir}/omnisci_web_server DESTINATION "bin")
add_custom_command(TARGET webserver COMMAND ${CMAKE_COMMAND} -E copy_directory ${source_dir} "${CMAKE_BINARY_DIR}/bin/")
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_BINARY_DIR}/bin/omnisci_web_server)
