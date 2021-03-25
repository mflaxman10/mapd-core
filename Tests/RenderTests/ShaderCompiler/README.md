### ShaderCompiler test data maintenance

Automation for maintaining input data and results is not in place yet. Input data consists of `ShaderManager::Builder` serialization files (JSON), which are deserialized by the test. These builders are processed to produce Spir-V which is then compared to the matching results data set:

* The Manual dataset files are created by loading the matching vega into vega-editor and producing the required artifacts. These could be replaced with more comprehensive coverage files based on be-render-tests.
* The Renderer dataset files are the non-dynamic shaders created during server startup.

Fast symbol Manual files are generated via 2 different builder files:
* `FastSymbolTest.json` vega generates `fastSymbolTemplate.vert.builder` and `fastSymbolTemplate.frag.builder`
* `FastSymbolTest_angle.json` vega generates `fastSymbolTemplate_passthru.vert.builder` and `fastSymbolTemplate.geom.builder`

Until we can control artifacts with vega metadata, the easiest way to generate artifacts is by using the environment variable control in Debug builds:

* Specify a path to save the artifacts to using `OMNISCI_shader_artifact_path`. This is generally useful so may as well add it to your .bashrc
* Start omnsci_server, first with `OMNISCI_always_save_shader_artifacts=builder` to generate the .builder serializations for all shaders. Restart the server this time setting `OMNISCI_always_save_shader_artifacts=spirv` to save out the spirv. This can be done in one run using `OMNISCI_always_save_shader_artifacts=all`, but that produces a lot of extra files as well (I may add a `tests` artifact type that just spits out stuff needed by the test infrastructure.