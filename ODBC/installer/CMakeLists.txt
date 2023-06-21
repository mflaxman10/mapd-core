cmake_minimum_required(VERSION 3.16)
if(MSVC)
  set(INSTALLER_TARGET installer)
  set(installer_source_files
    MapdInstaller.cpp
	MapdInstaller.rc)

  #set(CMAKE_RC_FLAGS "/D _UNICODE /D UNICODE /l 0x0409")
  set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /MT")
  add_executable(${INSTALLER_TARGET} ${installer_source_files})
  target_link_directories(${INSTALLER_TARGET} PRIVATE ${Boost_LIBRARY_DIRS})
  target_link_libraries(${INSTALLER_TARGET} odbc32.lib odbccp32.lib legacy_stdio_definitions.lib)
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)

  string(TOLOWER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_LOWER)
  if(NOT "${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "debug" AND NOT "${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "relwithdebinfo")
    set(CPACK_STRIP_FILES ON)
  endif()
  find_package(Git)
  execute_process(
    COMMAND ${GIT_EXECUTABLE} rev-parse --short=10 HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    )

  string(TIMESTAMP BUILD_DATE "%Y%m%d")
  set(CPACK_PACKAGE_VERSION "${VERSION_ODBC_RAW}-${BUILD_DATE}-${GIT_HASH}")
  set(CPACK_PACKAGE_VENDOR "HEAVY.AI, Inc.")
  set(CPACK_PACKAGE_CONTACT "support@heavy.ai")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "HEAVY.AI ODBC Driver")
  set(EULA_FILE "${CMAKE_SOURCE_DIR}/../EULA-EE.txt")
  set(CPACK_RESOURCE_FILE_LICENSE "${EULA_FILE}")
  set(HB "${CMAKE_PROJECT_NAME}")
  install(DIRECTORY ${CMAKE_SOURCE_DIR}/DataAccessComponents/ErrorMessages DESTINATION ${HB})
  install(TARGETS connection_test DESTINATION ${HB})
  if(MSVC)
    # install target brings the dll and lib.  
    set(T64 "${CMAKE_BINARY_DIR}/${CMAKE_PROJECT_NAME}64.dll")
    install(FILES ${T64} DESTINATION ${HB})
    install(TARGETS ${INSTALLER_TARGET} DESTINATION ${HB})
    set(T32 "${CMAKE_SOURCE_DIR}/xxx32/${CMAKE_PROJECT_NAME}32.dll")
    if(EXISTS "${T32}")
      install(FILES ${T32} DESTINATION ${HB})
    else()
      message(STATUS "Windows 32 bit build not found at [${T32}] for packaging")
    endif()

	install(FILES ${CMAKE_BINARY_DIR}/HeavyAIPBIC/HeavyAIPBIC.pqx DESTINATION ${HB}/HeavyAIPBIC)
	install(FILES ${CMAKE_BINARY_DIR}/HeavyAIPBIC/thumbprint.dat DESTINATION ${HB}/HeavyAIPBIC)
	install(FILES ${CMAKE_SOURCE_DIR}/HeavyAIPBIC/LICENSE DESTINATION ${HB}/HeavyAIPBIC)
	install(FILES ${CMAKE_BINARY_DIR}/HeavyAIPBIC/PBIC_README.md DESTINATION ${HB}/HeavyAIPBIC)

	install(FILES ${CMAKE_SOURCE_DIR}/HeavyAIAlteryx/HeavyAIODBC64.lua DESTINATION ${HB})

    install(DIRECTORY "${SIMBAENGINE_THIRDPARTY_DIR}/openssl/1.1.0/Windows_vs2015/release64md/bin/" DESTINATION ${HB} FILES_MATCHING PATTERN "*.dll")
    install(DIRECTORY "${SIMBAENGINE_THIRDPARTY_DIR}/openssl/1.1.0/Windows_vs2015/release32md/bin/" DESTINATION ${HB} FILES_MATCHING PATTERN "*.dll")

    install(DIRECTORY "${SIMBAENGINE_THIRDPARTY_DIR}/icu/53.1.x/Windows_vs2015/release32md/lib/" DESTINATION ${HB} FILES_MATCHING PATTERN "sbic*.dll")
    install(DIRECTORY "${SIMBAENGINE_THIRDPARTY_DIR}/icu/53.1.x/Windows_vs2015/release64md/lib/" DESTINATION ${HB} FILES_MATCHING PATTERN "sbic*.dll")

    file(TO_CMAKE_PATH $ENV{VCToolsRedistDir} REDIST_DIR)
    install(PROGRAMS "${REDIST_DIR}/vcredist_x64.exe" DESTINATION ${HB})
    install(PROGRAMS "${REDIST_DIR}/vcredist_x86.exe" DESTINATION ${HB})
  else()
    install(TARGETS ${ODBC_TARGET} DESTINATION ${HB})
	install(DIRECTORY ${CMAKE_SOURCE_DIR}/Configuration DESTINATION ${HB} FILES_MATCHING PATTERN "*.ini.skeleton")
  endif()
  set(CPACK_PACKAGE_FILE_NAME "${CMAKE_PROJECT_NAME}-${CPACK_PACKAGE_VERSION}-${CMAKE_SYSTEM_NAME}")
  set(CPACK_GENERATOR "TGZ")
  include(CPack)
endif()
