#include "workspace.hpp"

#include <algorithm>
#include <vector>
#include <QDockWidget>
#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QToolBar>
#include <rviz_common/display_context.hpp>
#include <rviz_common/display_group.hpp>
#include <rviz_common/panel.hpp>
#include <rviz_common/view_controller.hpp>
#include <rviz_common/view_manager.hpp>

namespace rviz_workspace_tool
{
using rviz_common::Display;
using rviz_common::DisplayGroup;
using rviz_common::properties::Property;

QString workspaceName(int number, const Config & workspace)
{
  QString name;
  workspace.mapGetString("Name", &name);
  return name.isEmpty() ? QString("Workspace %1").arg(number) : name;
}

bool includes(const Config & workspace, const QString & option)
{
  bool enabled = false;
  const auto flags = workspace.mapGetChild("Capture");
  if (flags.mapGetBool(option, &enabled)) {return enabled;}
  // Earlier snapshots had no separate list checkbox.
  return option == "Display list" && workspace.mapGetChild("Displays").listLength() > 0 &&
         (includes(workspace, "Display visibility") || includes(workspace, "Display properties"));
}

Workspaces readWorkspaces(const Config & tool)
{
  Workspaces result;
  const auto entries = tool.mapGetChild("Workspaces");
  for (int i = 0; i < entries.listLength(); ++i) {
    auto entry = entries.listChildAt(i);
    int number = 0;
    if (entry.mapGetInt("Slot", &number) && number >= 0 && number <= 9) {
      result[number] = entry;
    }
  }
  return result;
}

void writeWorkspaces(Config tool, const Workspaces & workspaces)
{
  auto entries = tool.mapMakeChild("Workspaces");
  entries.setType(Config::List);
  for (const auto & [number, workspace] : workspaces) {
    auto entry = entries.listAppendNew();
    entry.copy(workspace);
    entry.mapSetValue("Slot", number);
  }
}

namespace
{
// Keep QObject references only for this operation. A property change may
// synchronously cause another plugin to remove a display or property.
using Properties = QMap<QString, QPointer<Property>>;

Properties editableChildren(Property * parent)
{
  Properties children;
  for (int i = 0; parent && i < parent->numChildren(); ++i) {
    auto * child = parent->childAt(i);
    if (!child || !child->shouldBeSaved() || dynamic_cast<Display *>(child)) {continue;}
    const QString name = child->getName();
    if (children.contains(name)) {
      children[name] = nullptr;  // Ambiguous property.
    } else {
      children.insert(name, child);
    }
  }
  return children;
}
}  // namespace

bool matches(const Config & current, const Config & saved)
{
  if (current.getType() != saved.getType()) {return false;}
  if (saved.getType() == Config::Value) {
    // RViz reads YAML scalars back as strings.
    return current.getValue().toString() == saved.getValue().toString();
  }
  if (saved.getType() == Config::Map) {
    for (auto it = saved.mapIterator(); it.isValid(); it.advance()) {
      if (!matches(current.mapGetChild(it.currentKey()), it.currentChild())) {return false;}
    }
  } else if (saved.getType() == Config::List) {
    if (current.listLength() != saved.listLength()) {return false;}
    for (int i = 0; i < saved.listLength(); ++i) {
      if (!matches(current.listChildAt(i), saved.listChildAt(i))) {return false;}
    }
  }
  return true;
}

namespace
{
void applyProperty(QPointer<Property> property, const Config & saved)
{
  if (!property || !saved.isValid()) {return;}
  Config current;
  property->save(current);
  if (property && !matches(current, saved)) {property->load(saved);}
}

bool capturesDisplays(const Config & workspace)
{
  return includes(workspace, "Display list") || includes(workspace, "Display visibility") ||
         includes(workspace, "Display properties");
}

void captureDisplays(DisplayGroup * group, Config list, bool save_properties)
{
  list.setType(Config::List);
  for (int i = 0; i < group->numDisplays(); ++i) {
    auto * display = group->getDisplayAt(i);
    auto item = list.listAppendNew();
    if (auto * subgroup = dynamic_cast<DisplayGroup *>(display)) {
      captureDisplays(subgroup, item.mapMakeChild("Displays"), save_properties);
    } else if (save_properties) {
      display->save(item);
    }
    item.mapSetValue("Name", display->getName());
    item.mapSetValue("Class", display->getClassId());
    // isEnabled() also depends on the parent. Save the actual checkbox.
    item.mapSetValue("Enabled", display->getBool());
  }
}

// Early slots wrapped individual properties and called nested displays "Children".
Config displayConfig(const Config & item, bool legacy)
{
  if (!legacy) {return item;}
  Config result;
  const auto properties = item.mapGetChild("Properties");
  if (properties.isValid()) {result.copy(properties);}
  for (const auto * key : {"Name", "Class", "Enabled"}) {
    const auto value = item.mapGetChild(key);
    if (value.isValid()) {result.mapMakeChild(key).copy(value);}
  }
  return result;
}

void removeDisplay(DisplayGroup * group, Display * display)
{
  if (group && display && group->takeDisplay(display)) {
    // As in the Displays panel, allow pending Qt events to finish first.
    display->disconnect();
    display->deleteLater();
  }
}

using DisplayKey = std::pair<QString, QString>;
using Candidates = std::vector<QPointer<Display>>;

struct DisplayEntry
{
  DisplayKey key;
  Config config;
  Config children;
  QPointer<Display> display;
  bool created = false;

  void matchTopic(Candidates & candidates)
  {
    auto topic = config.mapGetChild("Topic");
    if (topic.getType() == Config::Map) {topic = topic.mapGetChild("Value");}
    if (topic.getType() != Config::Value) {return;}
    auto found = std::find_if(candidates.begin(), candidates.end(), [&](const auto & candidate) {
        const auto property = editableChildren(candidate).value("Topic");
        return property && property->getValue().toString() == topic.getValue().toString();
      });
    if (found != candidates.end()) {
      display = *found;
      candidates.erase(found);
    }
  }
};

struct DisplayRestore
{
  rviz_common::DisplayContext * context;
  bool sync_list;
  bool visibility;
  bool properties;
  bool legacy;

  int apply(QPointer<DisplayGroup> group, const Config & list) const
  {
    // An empty YAML sequence is read back as Config::Empty. A missing key
    // or malformed entry must never be treated as an instruction to clear.
    if (list.getType() != Config::List && list.getType() != Config::Empty) {return 1;}
    std::map<DisplayKey, Candidates> live;
    for (int i = 0; i < group->numDisplays(); ++i) {
      auto * display = group->getDisplayAt(i);
      live[{display->getName(), display->getClassId()}].push_back(display);
    }

    std::vector<DisplayEntry> entries;
    for (int i = 0; i < list.listLength(); ++i) {
      const auto item = list.listChildAt(i);
      QString name, type;
      if (!item.mapGetString("Name", &name) || !item.mapGetString("Class", &type) ||
        type.isEmpty())
      {
        return 1;
      }
      DisplayEntry entry{{name, type}, displayConfig(item, legacy),
        item.mapGetChild(legacy ? "Children" : "Displays"), nullptr};
      // Reserve exact topics before matching duplicates by occurrence.
      entry.matchTopic(live[entry.key]);
      entries.push_back(entry);
    }
    for (auto & entry : entries) {
      auto & candidates = live[entry.key];
      if (!entry.display && !candidates.empty()) {
        entry.display = candidates.front();
        candidates.erase(candidates.begin());
      }
    }

    // Create and name siblings before loading settings that refer to them.
    if (sync_list) {
      for (auto & entry : entries) {
        if (entry.display) {continue;}
        if (!group) {return 1;}
        entry.display = group->createDisplay(entry.key.second);
        if (!entry.display) {return 1;}
        entry.display->setName(entry.key.first);
        group->addDisplay(entry.display);
        if (!entry.display || !group) {return 1;}
        try {
          entry.display->initialize(context);
          entry.created = true;
        } catch (...) {
          removeDisplay(group, entry.display);
          throw;
        }
      }
    }

    int skipped = 0;
    for (const auto & entry : entries) {
      auto display = entry.display;
      if (!group || !display || display->getParent() != group) {++skipped; continue;}
      if (entry.created && !dynamic_cast<DisplayGroup *>(display.data())) {
        try {
          // RViz loads Value before the topic and Enabled afterwards.
          // Keep the new plugin inactive until it has its subscription settings.
          Config initial;
          initial.copy(entry.config);
          if (initial.mapGetChild("Enabled").isValid()) {initial.mapSetValue("Value", false);}
          display->load(initial);
        } catch (...) {
          removeDisplay(group, display);
          throw;
        }
        continue;
      }

      bool enabled = false;
      const bool change = (entry.created || visibility) &&
        entry.config.mapGetBool("Enabled", &enabled) && display->getBool() != enabled;
      if (change && !enabled) {display->setBool(false);}
      if (auto * child = dynamic_cast<DisplayGroup *>(display.data())) {
        // DisplayGroup::load() would destroy every existing child.
        skipped += apply(child, entry.children);
      } else if (properties && display) {
        for (const auto & property : editableChildren(display)) {
          if (property) {applyProperty(property, entry.config.mapGetChild(property->getName()));}
        }
      }
      if (display && change && enabled) {display->setBool(true);}
    }

    if (!sync_list || skipped || !group) {return skipped;}
    for (const auto & [key, extras] : live) {
      for (const auto & extra : extras) {
        if (group && extra) {removeDisplay(group, extra);}
      }
    }
    // Move surviving instances using the same model operations as drag and drop.
    int index = 0;
    for (const auto & entry : entries) {
      if (!group || !entry.display) {return 1;}
      if (group->getDisplayAt(index) != entry.display) {
        if (!group->takeDisplay(entry.display) || !entry.display || !group) {return 1;}
        group->addChild(entry.display, group->numChildren() - group->numDisplays() + index);
      }
      ++index;
    }
    return 0;
  }
};

using Docks = QMap<QString, QPointer<QDockWidget>>;

Docks panels(QMainWindow * window)
{
  Docks result;
  for (auto * dock : window->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
    const auto name = dock->objectName();
    if (name.isEmpty() || result.contains(name)) {
      result[name] = nullptr;  // Qt layout restoration requires unique names.
    } else {
      result[name] = dock;
    }
  }
  return result;
}

void capturePanels(QMainWindow * window, Config workspace)
{
  auto list = workspace.mapMakeChild("Panels");
  list.setType(Config::List);
  const auto docks = panels(window);
  for (const auto & dock : docks) {
    if (!dock) {continue;}
    auto entry = list.listAppendNew();
    entry.mapSetValue("Name", dock->objectName());
    entry.mapSetValue("Visible", !dock->isHidden());
    entry.mapSetValue("Area", static_cast<int>(window->dockWidgetArea(dock)));
  }
  if (includes(workspace, "Panel placement") && !docks.values().contains(nullptr)) {
    workspace.mapSetValue("Layout", QString::fromLatin1(window->saveState().toHex().constData()));
    workspace.mapSetValue("Qt major", QT_VERSION_MAJOR);
  }
}

void applyPanels(QMainWindow * window, const Config & workspace, QStringList & notes)
{
  const auto docks = panels(window);
  const auto list = workspace.mapGetChild("Panels");
  QMap<QString, Config> saved;
  for (int i = 0; i < list.listLength(); ++i) {
    auto entry = list.listChildAt(i);
    QString name;
    if (entry.mapGetString("Name", &name)) {saved.insert(name, entry);}
  }

  // Qt's layout includes visibility. Preserve current visibility when
  // restoring placement alone, including toolbars outside our control.
  const bool restore_visibility = includes(workspace, "Panel visibility") && list.isValid();
  QMap<QString, bool> visibility;
  for (auto it = docks.begin(); it != docks.end(); ++it) {
    if (!it.value()) {continue;}
    bool visible = !it.value()->isHidden();
    if (restore_visibility) {
      const auto entry = saved.constFind(it.key());
      if (entry != saved.cend()) {
        entry.value().mapGetBool("Visible", &visible);
      } else if (qobject_cast<rviz_common::Panel *>(it.value()->widget())) {
        // Hide panels added later. Other docks can belong to displays that
        // disable their subscriptions when hidden.
        visible = false;
      }
    }
    visibility.insert(it.key(), visible);
  }
  if (includes(workspace, "Panel placement")) {
    QString layout;
    int major = 0;
    const bool compatible = saved.keys() == docks.keys() && !docks.values().contains(nullptr) &&
      workspace.mapGetInt("Qt major", &major) && major == QT_VERSION_MAJOR &&
      workspace.mapGetString("Layout", &layout);
    bool restored = false;
    if (compatible) {
      std::vector<std::pair<QPointer<QToolBar>, bool>> bars;
      for (auto * bar : window->findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly)) {
        bars.emplace_back(bar, !bar->isHidden());
      }
      restored = window->restoreState(QByteArray::fromHex(layout.toLatin1()));
      for (const auto & [bar, visible] : bars) {
        if (bar && bar->isHidden() == visible) {bar->setVisible(visible);}
      }
    }
    if (!restored) {
      notes << "partial dock layout";
      // Different Qt major or changed panel set. Move only surviving named docks.
      for (auto it = saved.begin(); it != saved.end(); ++it) {
        auto dock = docks.value(it.key());
        int area = 0;
        if (!dock || !it.value().mapGetInt("Area", &area)) {continue;}
        if (area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea ||
          area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea)
        {
          if (window->dockWidgetArea(dock) != area) {
            window->addDockWidget(static_cast<Qt::DockWidgetArea>(area), dock);
          }
        }
      }
    }
  }
  for (auto it = visibility.begin(); it != visibility.end(); ++it) {
    auto dock = docks.value(it.key());
    if (dock && dock->isHidden() == it.value()) {dock->setVisible(it.value());}
  }
}

QPointer<Property> globalOption(DisplayGroup * root, const QString & name)
{
  if (!root) {return {};}
  auto globals = root->subProp("Global Options");
  return editableChildren(globals).value(name);
}
}  // namespace

void Scene::capture(Config workspace) const
{
  captureTools(workspace);
  auto * root = context->getRootDisplayGroup();
  auto * views = context->getViewManager();
  if (root && capturesDisplays(workspace)) {
    // A missing display needs its original topic even for a list-only slot.
    captureDisplays(root, workspace.mapMakeChild("Displays"),
      includes(workspace, "Display list") || includes(workspace, "Display properties"));
  }
  if (window && (includes(workspace, "Panel visibility") || includes(workspace, "Panel placement"))) {
    capturePanels(window, workspace);
  }
  for (const QString & name : {QString("Fixed Frame"), QString("Background Color")}) {
    if (includes(workspace, name)) {
      if (auto property = globalOption(root, name)) {
        property->save(workspace.mapMakeChild(name));
      }
    }
  }
  if (includes(workspace, "Camera") && views && views->getCurrent()) {
    views->getCurrent()->save(workspace.mapMakeChild("Camera"));
  }
}

QString Scene::apply(const Config & workspace) const
{
  auto * root = context->getRootDisplayGroup();
  auto * views = context->getViewManager();
  QStringList notes;
  const auto tool_note = applyTools(workspace);
  if (!tool_note.isEmpty()) {notes << tool_note;}
  for (const QString & name : {QString("Fixed Frame"), QString("Background Color")}) {
    auto value = workspace.mapGetChild(name);
    if (includes(workspace, name) && value.isValid()) {
      if (auto property = globalOption(root, name)) {
        applyProperty(property, value);
      }
    }
  }
  if (root && capturesDisplays(workspace)) {
    DisplayRestore restore{context, includes(workspace, "Display list"),
      includes(workspace, "Display visibility"), includes(workspace, "Display properties"),
      !workspace.mapGetChild("Capture").mapGetChild("Display list").isValid()};
    if (restore.apply(root, workspace.mapGetChild("Displays"))) {
      notes << "partial display restore";
    }
  }
  const auto camera = workspace.mapGetChild("Camera");
  QString type;
  if (views && includes(workspace, "Camera") && camera.mapGetString("Class", &type)) {
    auto * current = views->getCurrent();
    if (current && current->getClassId() != type && views->getDeclaredClassIdsFromFactory().contains(type)) {
      views->setCurrentViewControllerType(type);
      current = views->getCurrent();
    }
    if (current && current->getClassId() == type) {
      applyProperty(current, camera);
    } else {
      notes << "camera unavailable";
    }
  }
  if (window && (includes(workspace, "Panel visibility") || includes(workspace, "Panel placement"))) {
    applyPanels(window, workspace, notes);
  }
  return notes.join(", ");
}
}  // namespace rviz_workspace_tool
