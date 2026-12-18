#pragma once

#include <QPointer>
#include <rviz_common/tool.hpp>

#include "workspace.hpp"

namespace rviz_workspace_tool
{
class WorkspaceTool : public rviz_common::Tool
{
public:
  WorkspaceTool();
  ~WorkspaceTool() override;
  void onInitialize() override;
  void activate() override;
  void deactivate() override;
  int processKeyEvent(QKeyEvent * event, rviz_common::RenderPanel * panel) override;
  void load(const Config & config) override;
  void save(Config config) const override;

private:
  QMainWindow * window() const;
  Scene scene() const;
  void showHelp();
  void queueCommand(int number);
  void runCommand(Action action, int number);
  void saveSlot(int number);
  void deleteSlot(int number);
  void changed(const QString & message);

  Workspaces workspaces_;
  Action action_{Action::Load};
  QPointer<QWidget> help_;
};
}  // namespace rviz_workspace_tool
