function(generateShaderTemplates scriptsDir shaderManifest outputDir outputLib)
  find_package(PythonInterp REQUIRED)

  set(GEN_CPP_COMMAND
    ${PYTHON_EXECUTABLE} ${scriptsDir}/generate_shader_templates.py ${shaderManifest} -o ${outputDir}
    )

  list(APPEND GEN_CPP_COMMAND --spirv-experimental)

  message(STATUS "Configuring shader template generator")

  execute_process(
    COMMAND ${GEN_CPP_COMMAND} --print-dependencies
    OUTPUT_VARIABLE SHADER_CPP_DEPENDENCIES
    RESULT_VARIABLE RET
  )
  if (NOT RET EQUAL 0)
    message(FATAL_ERROR "Failed to get the shader to cpp dependencies")
  endif()

  execute_process(
    COMMAND ${GEN_CPP_COMMAND} --print-outputs
    OUTPUT_VARIABLE SHADER_CPP_OUTPUTS
    RESULT_VARIABLE RET
  )
  if (NOT RET EQUAL 0)
    message(FATAL_ERROR "Failed to get the shader to cpp outputs")
  endif()

  add_custom_command(
    COMMAND ${GEN_CPP_COMMAND}
    DEPENDS 
      ${scriptsDir}/generate_shader_templates.py
      ${SHADER_CPP_DEPENDENCIES} 
    OUTPUT ${SHADER_CPP_OUTPUTS}
    COMMENT "Generating shader cpp files"
  )

  add_custom_target(
    generate_shader_templates
    DEPENDS 
      ${scriptsDir}/generate_shader_templates.py
      ${SHADER_CPP_OUTPUTS}
  )

  add_library(${outputLib} ${SHADER_CPP_OUTPUTS})

endfunction()