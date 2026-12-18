cmake_minimum_required(VERSION 3.10)
project(rviz_workspace_tool)

find_package(ament_cmake REQUIRED)
find_package(pluginlib REQUIRED)
find_package(rviz_common REQUIRED)

add_library(${PROJECT_NAME} SHARED
  src/workspace.cpp
  src/workspace_tool.cpp
  src/workspace_tools.cpp
  src/workspace_ui.cpp)
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)
# RViz exports the matching Qt Widgets target on both Qt 5 and Qt 6.
target_link_libraries(${PROJECT_NAME} PRIVATE rviz_common::rviz_common pluginlib::pluginlib)
set_target_properties(${PROJECT_NAME} PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
pluginlib_export_plugin_description_file(rviz_common plugins.xml)
install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(DIRECTORY icons config docs DESTINATION share/${PROJECT_NAME})
install(FILES README.md DESTINATION share/${PROJECT_NAME})

ament_package()
