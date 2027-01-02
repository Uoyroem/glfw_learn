add_executable(glfw_learn_tests domain_tests.cc
                                "${CMAKE_SOURCE_DIR}/src/sandbox/fps_meter.cc")
target_include_directories(glfw_learn_tests PRIVATE
  "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(glfw_learn_tests PRIVATE glfw_learn_application glfw_learn_adapters glfw_learn_ui)
add_test(NAME glfw_learn_tests COMMAND glfw_learn_tests)

add_executable(glfw_learn_regression_tests regression_tests.cc)
target_link_libraries(glfw_learn_regression_tests PRIVATE glfw_learn_application
                                                          glfw_learn_adapters)
add_test(NAME glfw_learn_regression_tests COMMAND glfw_learn_regression_tests)
