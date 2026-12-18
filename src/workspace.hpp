#pragma once

#include <map>
#include <QString>
#include <rviz_common/config.hpp>

class QMainWindow;
namespace rviz_common
{
class DisplayContext;
}

namespace rviz_workspace_tool
{
using rviz_common::Config;
using Workspaces = std::map<int, Config>;

inline constexpr const char * options[] = {
  "Display list", "Display visibility", "Display properties", "Tool list", "Tool properties",
  "Panel visibility", "Panel placement", "Camera", "Fixed Frame", "Background Color"
};

enum class Action {Load, Save, Delete};

QString workspaceName(int number, const Config & workspace);
bool includes(const Config & workspace, const QString & option);
bool matches(const Config & current, const Config & saved);
Workspaces readWorkspaces(const Config & tool);
void writeWorkspaces(Config tool, const Workspaces & workspaces);

struct Scene
{
  QMainWindow * window;
  rviz_common::DisplayContext * context;

  void capture(Config workspace) const;
  QString apply(const Config & workspace) const;
  void captureTools(Config workspace) const;
  QString applyTools(const Config & workspace) const;
  void saveToolbarOrder(Config tool) const;
  void restoreToolbarOrder(const Config & tool) const;
};
}  // namespace rviz_workspace_tool
