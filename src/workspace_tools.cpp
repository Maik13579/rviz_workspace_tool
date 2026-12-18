#include "workspace_tool.hpp"

#include <algorithm>
#include <QAction>
#include <QActionGroup>
#include <QMainWindow>
#include <QSet>
#include <QToolBar>
#include <rviz_common/display_context.hpp>
#include <rviz_common/tool_manager.hpp>

namespace rviz_workspace_tool
{
namespace
{
using rviz_common::Tool;
using rviz_common::ToolManager;

constexpr auto workspace_class = "rviz_workspace_tool/WorkspaceTool";

bool isWorkspace(Tool * tool)
{
  return dynamic_cast<WorkspaceTool *>(tool) || tool->getClassId() == workspace_class;
}

// ToolManager can append and remove, but has no move operation. RViz adds its
// checkable actions to one QActionGroup in registration order. Moving a button
// in the toolbar leaves that order and the actual tool instance intact.
struct Toolbar
{
  QToolBar * bar;
  QList<Tool *> registered;
  QList<Tool *> visible;
  QList<QAction *> actions;

  Toolbar(QMainWindow * window, ToolManager * manager)
  : bar(window ? window->findChild<QToolBar *>("Tools", Qt::FindDirectChildrenOnly) : nullptr)
  {
    for (int i = 0; i < manager->numTools(); ++i) {
      registered.append(manager->getTool(i));
    }
    visible = registered;
    if (!bar) {return;}

    const auto buttons = bar->actions();
    for (auto * button : buttons) {
      if (!button->isCheckable() || !button->actionGroup()) {continue;}
      QList<QAction *> group;
      for (auto * action : button->actionGroup()->actions()) {
        if (action->isCheckable() && buttons.contains(action)) {group.append(action);}
      }
      if (group.size() != registered.size()) {continue;}
      actions = group;
      visible.clear();
      for (auto * action : buttons) {
        const int index = actions.indexOf(action);
        if (index >= 0) {visible.append(registered[index]);}
      }
      break;
    }
  }

  bool arrange(const QStringList & classes)
  {
    auto remaining = visible;
    QList<Tool *> desired;
    for (const auto & id : classes) {
      auto match = std::find_if(remaining.begin(), remaining.end(), [&](Tool * tool) {
          return !isWorkspace(tool) && tool->getClassId() == id;
        });
      if (match == remaining.end()) {return false;}
      desired.append(*match);
      remaining.erase(match);
    }
    // An edited RViz file may have more tools than its saved toolbar order.
    for (auto * tool : remaining) {
      if (!isWorkspace(tool)) {return false;}
    }
    // Leave WS at its current position and never move the +/- actions.
    for (int i = 0; i < visible.size(); ++i) {
      if (isWorkspace(visible[i])) {desired.insert(i, visible[i]);}
    }
    if (desired == visible) {return true;}
    if (actions.isEmpty()) {return false;}
    for (int i = 0; i < desired.size(); ++i) {
      if (desired[i] == visible[i]) {continue;}
      auto * before = actions[registered.indexOf(visible[i])];
      bar->insertAction(before, actions[registered.indexOf(desired[i])]);
      visible.move(visible.indexOf(desired[i]), i);
    }
    return true;
  }
};

void selectFallback(ToolManager * manager, Tool * fallback)
{
  manager->setDefaultTool(fallback);
  if (manager->getCurrentTool() != fallback) {manager->setCurrentTool(fallback);}
}
}  // namespace

void Scene::saveToolbarOrder(Config tool) const
{
  Toolbar toolbar(window, context->getToolManager());
  if (toolbar.visible == toolbar.registered) {return;}
  auto order = tool.mapMakeChild("Toolbar order");
  for (auto * item : toolbar.visible) {
    if (!isWorkspace(item)) {order.listAppendNew().setValue(item->getClassId());}
  }
}

void Scene::restoreToolbarOrder(const Config & order) const
{
  auto * manager = context->getToolManager();
  Toolbar toolbar(window, manager);
  QStringList classes;
  for (int i = 0; i < order.listLength(); ++i) {
    classes.append(order.listChildAt(i).getValue().toString());
  }
  if (!classes.isEmpty()) {toolbar.arrange(classes);}

  // Removing the original default can leave WS first in RViz's saved tool list.
  // Escape and completed commands must return to a regular tool on reopening.
  if (manager->getDefaultTool() && isWorkspace(manager->getDefaultTool())) {
    for (auto * tool : toolbar.visible) {
      if (!isWorkspace(tool)) {
        selectFallback(manager, tool);
        break;
      }
    }
  }
}

void Scene::captureTools(Config workspace) const
{
  const bool properties = includes(workspace, "Tool properties");
  if (!properties && !includes(workspace, "Tool list")) {return;}

  const Toolbar toolbar(window, context->getToolManager());
  auto list = workspace.mapMakeChild("Tools");
  list.setType(Config::List);
  for (auto * tool : toolbar.visible) {
    if (isWorkspace(tool)) {continue;}  // Never recurse into WorkspaceTool::save().
    auto item = list.listAppendNew();
    if (properties) {tool->save(item);}
    item.mapSetValue("Class", tool->getClassId());
  }
}

QString Scene::applyTools(const Config & workspace) const
{
  const bool sync_list = includes(workspace, "Tool list");
  const bool properties = includes(workspace, "Tool properties");
  if (!sync_list && !properties) {return {};}

  auto * manager = context->getToolManager();
  const auto list = workspace.mapGetChild("Tools");
  if (list.listLength() == 0) {return "empty tool list skipped";}

  QList<QPointer<Tool>> extras;
  for (int i = 0; i < manager->numTools(); ++i) {
    auto * tool = manager->getTool(i);
    if (!isWorkspace(tool)) {extras.append(tool);}
  }

  QStringList classes;
  QList<QPointer<Tool>> wanted;
  for (int i = 0; i < list.listLength(); ++i) {
    QString id;
    if (!list.listChildAt(i).mapGetString("Class", &id) || id.isEmpty() || id == workspace_class) {
      return "invalid tool list skipped";
    }
    classes.append(id);
    auto match = std::find_if(extras.begin(), extras.end(), [&](const auto & tool) {
        return tool && tool->getClassId() == id;
      });
    if (match == extras.end()) {
      wanted.append(QPointer<Tool>());
    } else {
      wanted.append(*match);
      extras.erase(match);
    }
  }

  if (sync_list && wanted.contains(nullptr)) {
    QSet<QString> available;
    for (const auto & plugin : manager->getFactory()->getDeclaredPlugins()) {
      available.insert(plugin.id);
    }
    for (int i = 0; i < wanted.size(); ++i) {
      if (!wanted[i] && !available.contains(classes[i])) {
        return QString("tool unavailable: %1").arg(classes[i]);
      }
    }
  }

  // Create and configure replacements before removing any live tools.
  for (int i = 0; i < wanted.size(); ++i) {
    auto & tool = wanted[i];
    const bool create = !tool && sync_list;
    if (create) {tool = manager->addTool(classes[i]);}
    if (!tool || (!create && !properties)) {continue;}
    Config current;
    tool->save(current);
    // RViz substitutes a FailedTool with no saved class if loading fails.
    if (create && !current.mapGetChild("Class").isValid()) {
      for (int j = manager->numTools() - 1; j >= 0; --j) {
        if (manager->getTool(j) == tool) {manager->removeTool(j); break;}
      }
      return QString("tool failed to load: %1").arg(classes[i]);
    }
    const auto saved = list.listChildAt(i);
    if (properties && tool && !matches(current, saved)) {tool->load(saved);}
  }
  if (wanted.contains(nullptr)) {return "missing tools skipped";}
  if (!sync_list) {return {};}

  if (!wanted.contains(manager->getDefaultTool())) {
    selectFallback(manager, wanted.first());
  } else if (extras.contains(manager->getCurrentTool())) {
    manager->setCurrentTool(manager->getDefaultTool());
  }
  for (int i = manager->numTools() - 1; i >= 0; --i) {
    if (extras.contains(manager->getTool(i))) {manager->removeTool(i);}
  }
  if (!Toolbar(window, manager).arrange(classes)) {return "tool order unavailable";}
  return {};
}
}  // namespace rviz_workspace_tool
