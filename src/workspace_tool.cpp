#include "workspace_tool.hpp"

#include <exception>
#include <QKeyEvent>
#include <QMainWindow>
#include <QTimer>
#include <pluginlib/class_list_macros.hpp>
#include <rviz_common/display_context.hpp>
#include <rviz_common/tool_manager.hpp>
#include <rviz_common/window_manager_interface.hpp>

namespace rviz_workspace_tool
{
WorkspaceTool::WorkspaceTool()
{
  shortcut_key_ = 'w';
  access_all_keys_ = true;  // S must not activate Select during a workspace command.
}

WorkspaceTool::~WorkspaceTool()
{
  deactivate();
}

void WorkspaceTool::onInitialize()
{
  setName("WS");
  setDescription("Tap a workspace or press W then 1–9 or 0. S to save, D to delete.");
}

QMainWindow * WorkspaceTool::window() const
{
  auto * manager = context_->getWindowManager();
  return manager ? qobject_cast<QMainWindow *>(manager->getParentWindow()) : nullptr;
}

Scene WorkspaceTool::scene() const
{
  return {window(), context_};
}

void WorkspaceTool::activate()
{
  action_ = Action::Load;
  showHelp();
}

void WorkspaceTool::deactivate()
{
  if (help_) {
    help_->hide();
    help_->deleteLater();
    help_.clear();
  }
}

int WorkspaceTool::processKeyEvent(QKeyEvent * event, rviz_common::RenderPanel *)
{
  if (event->isAutoRepeat()) {return 0;}
  const int key = event->key();
  if (key == Qt::Key_S || key == Qt::Key_D) {
    action_ = key == Qt::Key_S ? Action::Save : Action::Delete;
    showHelp();
    return 0;
  }
  if (key >= Qt::Key_0 && key <= Qt::Key_9) {
    queueCommand(key - Qt::Key_0);
    return Finished;
  }
  return 0;
}

void WorkspaceTool::queueCommand(int number)
{
  // Both key and button handlers let RViz deactivate WS before opening a dialog.
  QTimer::singleShot(0, this, [this, action = action_, number]() {
    runCommand(action, number);
  });
}

void WorkspaceTool::runCommand(Action action, int number)
{
  const auto found = workspaces_.find(number);
  if (action == Action::Save) {
    saveSlot(number);
  } else if (found == workspaces_.end()) {
    setStatus(QString("Workspace %1 is empty. Press W S %1 to save it.").arg(number));
  } else if (action == Action::Delete) {
    deleteSlot(number);
  } else {
    try {
      const auto workspace = found->second;
      const QString notes = scene().apply(workspace);
      context_->queueRender();
      QString message = QString("Loaded %1 · %2").arg(number).arg(workspaceName(number, workspace));
      if (!notes.isEmpty()) {message += " (" + notes + ")";}
      changed(message);
    } catch (const std::exception & error) {
      setStatus(QString("Workspace restoration interrupted: %1").arg(error.what()));
    }
  }
}

void WorkspaceTool::changed(const QString & message)
{
  Q_EMIT context_->getToolManager()->configChanged();
  setStatus(message);
}

void WorkspaceTool::load(const Config & config)
{
  Tool::load(config);
  workspaces_ = readWorkspaces(config);
  // RViz loads tools sequentially. Wait for the rest of the toolbar.
  const auto order = config.mapGetChild("Toolbar order");
  QTimer::singleShot(0, this, [this, order]() {scene().restoreToolbarOrder(order);});
}

void WorkspaceTool::save(Config config) const
{
  Tool::save(config);
  writeWorkspaces(config, workspaces_);
  if (context_) {scene().saveToolbarOrder(config);}
}
}  // namespace rviz_workspace_tool

PLUGINLIB_EXPORT_CLASS(rviz_workspace_tool::WorkspaceTool, rviz_common::Tool)
