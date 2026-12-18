#include "workspace_tool.hpp"

#include <algorithm>
#include <exception>
#include <iterator>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

namespace rviz_workspace_tool
{
namespace
{
class OptionBox : public QCheckBox
{
public:
  using QCheckBox::QCheckBox;

  // Let a finger tap anywhere on the row, including the space after the text.
  bool hitButton(const QPoint & position) const override {return rect().contains(position);}
};
}  // namespace

void WorkspaceTool::showHelp()
{
  auto * parent = window();
  if (!parent) {
    setStatus("Workspaces require an RViz main window");
    QTimer::singleShot(0, this, &WorkspaceTool::close);
    return;
  }
  deactivate();

  // Measure on every opening so resizing RViz or moving it to another monitor
  // also resizes the picker. Qt reports both geometries in logical pixels.
  auto * monitor = parent->windowHandle() ? parent->windowHandle()->screen() : nullptr;
  if (!monitor) {monitor = QGuiApplication::primaryScreen();}
  const QRect screen = monitor ? monitor->availableGeometry() : parent->frameGeometry();
  const QSize size = (parent->size() * 0.8).boundedTo(screen.size() * 0.9);
  const int text = std::max(14, std::min(size.width() / 28, size.height() / 24));
  const int gap = text * 2 / 5;
  const int margin = text * 2 / 3;
  const int badge = text * 2;

  // The OGRE viewport is a native window and can cover ordinary child widgets.
  auto * card = new QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
  card->setAttribute(Qt::WA_ShowWithoutActivating);
  help_ = card;
  card->setObjectName("workspaceHelp");
  card->setFixedSize(size);
  card->setStyleSheet(QStringLiteral(
    "QFrame#workspaceHelp { background: #192733; border: 1px solid #536a7c; border-radius: 12px; }"
    "QLabel { color: #eef5fa; background: transparent; font-size: %1px; }"
    "QLabel#heading { font-size: %2px; font-weight: bold; }"
    "QLabel#key { color: #7ee5d1; background: #304757; border-radius: 6px; font-weight: bold; }"
    "QPushButton { color: #eef5fa; background: #263b4c; border: 1px solid #496076;"
    " border-radius: 8px; font-size: %3px; font-weight: bold; }"
    "QPushButton:hover { border-color: #7ee5d1; }"
    "QPushButton:pressed { background: #426075; }"
    "QPushButton:disabled { background: #202f3c; border-color: #354859; }"
    "QLabel:disabled { color: #90a6b8; }"
    "QPushButton#active { background: #7ee5d1; color: #122835; }"
    "QPushButton#deleting { background: #ffb6a8; color: #47211c; }")
    .arg(text).arg(text * 5 / 4).arg(text * 9 / 10));

  auto * layout = new QVBoxLayout(card);
  layout->setContentsMargins(margin, margin, margin, margin);
  layout->setSpacing(gap);
  auto * header = new QHBoxLayout();
  header->setSpacing(gap);
  auto * heading = new QLabel("Workspaces", card);
  heading->setObjectName("heading");
  header->addWidget(heading, 2);
  auto * cancel = new QPushButton("Cancel  (Esc)", card);
  cancel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  cancel->setFocusPolicy(Qt::NoFocus);
  connect(cancel, &QPushButton::clicked, this, &WorkspaceTool::close);
  header->addWidget(cancel, 1);
  layout->addLayout(header, 1);

  auto * modes = new QHBoxLayout();
  modes->setSpacing(gap);
  auto add_mode = [this, modes, card](Action mode, const QString & label) {
      auto * button = new QPushButton(label, card);
      button->setFocusPolicy(Qt::NoFocus);
      button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
      if (mode == action_) {
        button->setObjectName(mode == Action::Delete ? "deleting" : "active");
      }
      connect(button, &QPushButton::clicked, this, [this, mode]() {
        action_ = mode;
        showHelp();
      });
      modes->addWidget(button, 1);
    };
  add_mode(Action::Load, "Load");
  add_mode(Action::Save, "Save  (S)");
  add_mode(Action::Delete, "Delete  (D)");
  layout->addLayout(modes, 1);

  auto * grid = new QGridLayout();
  grid->setSpacing(gap);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 1);
  const int slot_width = (size.width() - 2 * margin - gap - 2) / 2;
  const int label_width = std::max(0, slot_width - badge - 3 * gap - 2);
  for (int index = 0; index < 10; ++index) {
    const int number = (index + 1) % 10;
    const auto it = workspaces_.find(number);
    const bool empty = it == workspaces_.end();
    const QString name = empty ? "Empty" : workspaceName(number, it->second);
    auto * button = new QPushButton(card);
    button->setAccessibleName(QString("%1 · %2").arg(number).arg(name));
    button->setFocusPolicy(Qt::NoFocus);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    button->setEnabled(!empty || action_ == Action::Save);
    auto * content = new QHBoxLayout(button);
    content->setContentsMargins(gap, 0, gap, 0);
    content->setSpacing(gap);
    auto * key = new QLabel(QString::number(number), button);
    key->setAttribute(Qt::WA_TransparentForMouseEvents);
    key->setObjectName("key");
    key->setAlignment(Qt::AlignCenter);
    key->setFixedSize(badge, badge);
    content->addWidget(key);
    auto * label = new QLabel(button);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    label->setTextFormat(Qt::PlainText);
    label->ensurePolished();
    label->setText(label->fontMetrics().elidedText(name, Qt::ElideRight, label_width));
    content->addWidget(label, 1);
    connect(button, &QPushButton::clicked, this, [this, number]() {
      queueCommand(number);
      Q_EMIT close();
    });
    grid->addWidget(button, index % 5, index / 5);
  }
  layout->addLayout(grid, 6);
  QPoint origin = parent->mapToGlobal(parent->rect().center()) - card->rect().center();
  origin.setX(std::max(screen.left(), std::min(origin.x(), screen.right() - card->width() + 1)));
  origin.setY(std::max(screen.top(), std::min(origin.y(), screen.bottom() - card->height() + 1)));
  card->move(origin);
  card->show();
  card->raise();
  setStatus("Choose a workspace (1–9 or 0) · S Save · D Delete · Esc Cancel");
}

void WorkspaceTool::saveSlot(int number)
{
  const auto it = workspaces_.find(number);
  const bool overwrite = it != workspaces_.end();
  const Config previous = overwrite ? it->second : Config();
  auto * dialog = new QDialog(window());
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(QString("Save workspace %1").arg(number));
  auto * layout = new QVBoxLayout(dialog);
  layout->addWidget(new QLabel(overwrite ? "Replace the saved workspace" : "Workspace name"));
  auto * name = new QLineEdit(workspaceName(number, previous), dialog);
  name->setMinimumHeight(40);
  name->setMaxLength(80);
  name->selectAll();
  layout->addWidget(name);
  layout->addSpacing(6);
  auto * settings = new QHBoxLayout();
  settings->addWidget(new QLabel("Settings to restore"), 1);
  layout->addLayout(settings);
  auto * buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
  auto * save_button = buttons->button(QDialogButtonBox::Save);
  if (overwrite) {save_button->setText("Overwrite");}
  for (auto * button : buttons->buttons()) {button->setMinimumSize(108, 44);}

  QList<QCheckBox *> boxes;
  auto * choices = new QGridLayout();
  constexpr int rows = (std::size(options) + 1) / 2;
  for (const auto * option : options) {
    auto * box = new OptionBox(option, dialog);
    box->setObjectName(option);
    if (box->text() == "Display list" || box->text() == "Tool list") {
      box->setText(box->text() + " (add, remove and reorder)");
    }
    box->setMinimumHeight(40);
    box->setChecked(!overwrite || includes(previous, option));
    choices->addWidget(box, boxes.size() % rows, boxes.size() / rows);
    boxes.append(box);
  }
  layout->addLayout(choices);
  for (const bool checked : {true, false}) {
    auto * button = new QPushButton(checked ? "Enable all" : "Disable all", dialog);
    button->setMinimumSize(108, 44);
    button->setAutoDefault(false);
    connect(button, &QPushButton::clicked, dialog, [boxes, checked]() {
      for (auto * box : boxes) {box->setChecked(checked);}
    });
    settings->addWidget(button);
  }
  auto validate = [boxes, save_button]() {
      save_button->setEnabled(std::any_of(boxes.begin(), boxes.end(),
        [](QCheckBox * box) {return box->isChecked();}));
    };
  for (auto * box : boxes) {connect(box, &QCheckBox::toggled, dialog, validate);}
  validate();
  layout->addSpacing(6);
  layout->addWidget(new QLabel("Use Ctrl+S in RViz to write changes to the .rviz file."));
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
  connect(dialog, &QDialog::accepted, this, [this, number, boxes, name]() {
    Config workspace;
    workspace.mapSetValue("Name", name->text().trimmed());
    auto flags = workspace.mapMakeChild("Capture");
    for (auto * box : boxes) {flags.mapSetValue(box->objectName(), box->isChecked());}
    try {
      scene().capture(workspace);
      workspaces_[number] = workspace;
      changed(QString("Saved %1 · %2. Ctrl+S writes the RViz file.")
        .arg(number).arg(workspaceName(number, workspace)));
    } catch (const std::exception & error) {
      setStatus(QString("Workspace capture failed: %1").arg(error.what()));
    }
  });
  dialog->open();
}

void WorkspaceTool::deleteSlot(int number)
{
  auto * dialog = new QMessageBox(QMessageBox::Question, "Delete workspace",
    QString("Delete workspace %1 “%2”? The current view will stay open.")
    .arg(number).arg(workspaceName(number, workspaces_.at(number))),
    QMessageBox::Yes | QMessageBox::Cancel, window());
  dialog->setTextFormat(Qt::PlainText);
  dialog->setDefaultButton(QMessageBox::Cancel);
  for (auto * button : dialog->buttons()) {button->setMinimumSize(108, 44);}
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  connect(dialog, &QDialog::finished, this, [this, number](int answer) {
    if (answer == QMessageBox::Yes) {
      workspaces_.erase(number);
      changed(QString("Deleted workspace %1. Ctrl+S writes the RViz file.").arg(number));
    }
  });
  dialog->open();
}
}  // namespace rviz_workspace_tool
