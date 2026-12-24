add_executable (onetri onetri.cpp ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/simple_vs.cso ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/simple_ps.cso ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/simple_cs.cso)
add_executable (raytri raytri.cpp ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/simple_ray.cso ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/simple3d_vs.cso ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/simple3d_ps.cso)
add_executable (gradtest gradtest.cpp ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/color_vs.cso ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/color_ps.cso)
add_executable (animtest animtest.cpp
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/anim3d_vs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/anim3d_ps.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/visibility_cs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/anim3d_cs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/anim3d_load_cs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/sky_vs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/sky_ps.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/terrain_vs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/terrain_ps.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/fur_vs.cso
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/fur_ps.cso
)

function(add_hlsl_shader SHADER_TYPE INPUT_FILE OUTPUT_FILE ENTRY ARGS)
	add_custom_command(
		OUTPUT ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${OUTPUT_FILE}
		COMMAND dxc -E ${ENTRY} -T \"${SHADER_TYPE}\" "$<IF:$<CONFIG:Debug>,-Od;-Qembed_debug;-Zi,-O3>" ${ARGS} -Fo ${OUTPUT_FILE} ../test/${INPUT_FILE}
		MAIN_DEPENDENCY ${INPUT_FILE}
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND_EXPAND_LISTS
	)
endfunction()

add_hlsl_shader(vs_6_0 "shaders/simple_vs.hlsl" "simple_vs.cso" "main" "")
add_hlsl_shader(ps_6_0 "shaders/simple_ps.hlsl" "simple_ps.cso" "main" "")
add_hlsl_shader(cs_6_0 "shaders/simple_cs.hlsl" "simple_cs.cso" "main" "")
add_hlsl_shader(lib_6_3 "shaders/simple_ray.hlsl" "simple_ray.cso" "main" "")
add_hlsl_shader(vs_6_0 "shaders/simple3d.hlsl" "simple3d_vs.cso" "vs_main" "")
add_hlsl_shader(ps_6_0 "shaders/simple3d.hlsl" "simple3d_ps.cso" "ps_main" "")
add_hlsl_shader(vs_6_0 "shaders/color.hlsl" "color_vs.cso" "vs_main" "")
add_hlsl_shader(ps_6_0 "shaders/color.hlsl" "color_ps.cso" "ps_main" "")
add_hlsl_shader(vs_6_0 "shaders/anim3d.hlsl" "anim3d_vs.cso" "vs_main" "")
add_hlsl_shader(ps_6_0 "shaders/anim3d.hlsl" "anim3d_ps.cso" "ps_main" "")
add_hlsl_shader(cs_6_0 "shaders/anim3d.hlsl" "visibility_cs.cso" "cs_visibility" "")
add_hlsl_shader(cs_6_0 "shaders/anim3d.hlsl" "anim3d_cs.cso" "cs_main" "")
add_hlsl_shader(cs_6_0 "shaders/anim3d.hlsl" "anim3d_load_cs.cso" "cs_main" "-D USE_LOAD")
add_hlsl_shader(vs_6_0 "shaders/anim3d.hlsl" "sky_vs.cso" "sky_vs" "")
add_hlsl_shader(ps_6_0 "shaders/anim3d.hlsl" "sky_ps.cso" "sky_ps" "")
add_hlsl_shader(vs_6_0 "shaders/anim3d.hlsl" "terrain_vs.cso" "terrain_vs" "")
add_hlsl_shader(ps_6_0 "shaders/anim3d.hlsl" "terrain_ps.cso" "terrain_ps" "")
add_hlsl_shader(vs_6_0 "shaders/anim3d.hlsl" "fur_vs.cso" "vs_fur" "")
add_hlsl_shader(ps_6_0 "shaders/anim3d.hlsl" "fur_ps.cso" "ps_fur" "")

target_link_libraries(onetri ${PROJ})
target_link_libraries(raytri ${PROJ})
target_link_libraries(gradtest ${PROJ})
target_link_libraries(animtest ${PROJ})

enable_testing()
add_test(onetri onetri)
add_test(raytri raytri)
