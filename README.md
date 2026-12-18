# RViz Workspace Tool

[![ROS 2 Humble](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-humble.yml/badge.svg?branch=main&event=push)](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-humble.yml?query=branch%3Amain+event%3Apush)
[![ROS 2 Jazzy](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-jazzy.yml/badge.svg?branch=main&event=push)](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-jazzy.yml?query=branch%3Amain+event%3Apush)
[![ROS 2 Lyrical](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-lyrical.yml/badge.svg?branch=main&event=push)](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-lyrical.yml?query=branch%3Amain+event%3Apush)
[![ROS 2 Rolling](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-rolling.yml/badge.svg?branch=main&event=push)](https://github.com/Maik13579/rviz_workspace_tool/actions/workflows/ros2-rolling.yml?query=branch%3Amain+event%3Apush)

Switch between a navigation map, a robot close-up and a lidar view without
reloading RViz. **WS** stores up to ten named workspaces in one `.rviz` file.
Each workspace can restore a whole scene or just the settings you choose.

![RViz switching from a top-down map to a robot close-up and a local costmap with live lidar returns](docs/workspaces.gif)

## Build

With ROS 2 sourced and this repository in your workspace's `src` directory,
run these commands from the workspace root.

```bash
rosdep install --from-paths src --ignore-src -y
colcon build --packages-select rviz_workspace_tool
source install/setup.bash
```

The plugin uses the Qt version linked by RViz.

## Try it without a robot

```bash
rviz2 -d "$(ros2 pkg prefix --share rviz_workspace_tool)/config/workspaces.rviz"
```

Press **W 2** for the floor plan, **W 3** to inspect the dock, then **W 1**
to restore the warehouse racks and original toolbar. The floor plan and dock
both include **Publish Point**, configured for `/floor_point` and `/dock_point`
respectively. **W 6** changes only the camera. **W 7** hides the Displays
panel and **W 8** brings it back.

## Save your own workspaces

In an existing RViz configuration, select **+** on the toolbar and add
`rviz_workspace_tool/WorkspaceTool`. Click **WS** or focus the 3D view
and press the keys in sequence. Use any digit from **0** to **9**.

| Keys | Action |
| --- | --- |
| **W** | Open the workspace picker |
| **W 1** | Load slot 1 |
| **W S 1** | Name and save slot 1, or confirm an overwrite |
| **W D 1** | Confirm deletion of slot 1 |
| **Esc** | Cancel |

**Save the RViz configuration with Ctrl+S to keep your workspaces.**
Use **File → Save Config As** for a personal copy of an example.
Switching away leaves the saved snapshot unchanged.

### What gets restored

- **Display list** recreates missing displays with their saved topics, restores
  group order and **removes extra displays**, including unsaved additions.
  Uncheck it to keep your current display list.
- **Display visibility** and **Display properties** control changes to existing
  displays. WS matches by group, name and class, then by topic and list order
  for duplicates.
- **Tool list** adds missing tools, removes extra tools and restores toolbar
  order. Matching tools stay loaded. WS itself stays available, and switching
  workspaces returns you to the default tool.
- **Tool properties** restores settings such as the Publish Point topic.
  Select this alone to update matching tools without changing the toolbar.
  With only **Tool list** selected, new tools use their defaults.
- **Panel visibility** and **Panel placement** show, hide and arrange existing
  panels. Panel plugins stay loaded. If a panel is missing or the Qt major
  version changes, WS falls back to restoring dock areas.
- **Camera**, **Fixed Frame** and **Background Color** can each be restored
  independently. For a camera shortcut, choose **Disable all** and then
  select **Camera** when saving.
