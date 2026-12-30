"""
Coustom OS — File Manager.

Simple single-directory navigator with address bar, icon/list view,
navigation buttons, and context menu.
"""

import os
import subprocess
import shutil
import sys

from PyQt6.QtCore import Qt, QDir, QModelIndex, QFileInfo, QProcess
from PyQt6.QtGui import QFont, QAction, QIcon, QKeySequence, QFileSystemModel
from PyQt6.QtWidgets import (
    QMainWindow, QWidget, QVBoxLayout, QHBoxLayout, QLineEdit,
    QPushButton, QListView, QTreeView, QMenu,
    QToolBar, QStatusBar, QMessageBox, QInputDialog, QHeaderView,
    QSizePolicy, QApplication, QAbstractItemView, QSplitter,
)

from config import settings
from icons import make_arrow_icon, make_home_icon


class FileManager(QMainWindow):
    """Minimal but functional single-directory file manager."""

    def __init__(self, start_path: str = None, parent=None):
        super().__init__(parent)
        self._history: list[str] = []
        self._history_pos: int = -1
        self._current_path: str = start_path or str(os.path.expanduser("~"))

        self.setWindowTitle("Files — Coustom OS")
        self.setMinimumSize(720, 480)
        self.resize(900, 560)

        self._apply_theme()
        self._setup_model()
        self._build_ui()
        self._navigate_to(self._current_path, add_history=True)

    # -- theme --------------------------------------------------------------

    def _apply_theme(self):
        self.setStyleSheet(f"""
            QMainWindow {{
                background: {settings['desktop_bg']};
            }}
            QToolBar {{
                background: {settings['taskbar_bg']};
                border: none;
                spacing: 4px;
                padding: 4px;
            }}
            QLineEdit {{
                background: {settings['taskbar_hover']};
                color: {settings['taskbar_fg']};
                border: 1px solid {settings['taskbar_active']};
                border-radius: {settings['border_radius']}px;
                padding: 4px 8px;
                font-size: {settings['font_size']}px;
            }}
            QListView, QTreeView {{
                background: {settings['desktop_bg']};
                color: {settings['taskbar_fg']};
                border: none;
                font-size: {settings['font_size']}px;
            }}
            QListView::item:hover, QTreeView::item:hover {{
                background: {settings['taskbar_hover']};
            }}
            QListView::item:selected, QTreeView::item:selected {{
                background: {settings['taskbar_accent']};
                color: #11111b;
            }}
            QHeaderView::section {{
                background: {settings['taskbar_bg']};
                color: {settings['taskbar_fg']};
                border: none;
                padding: 4px 8px;
                font-size: {settings['font_size'] - 1}px;
            }}
            QStatusBar {{
                background: {settings['taskbar_bg']};
                color: {settings['taskbar_fg']};
                font-size: {settings['font_size'] - 1}px;
            }}
            QMenu {{
                background: {settings['startmenu_bg']};
                color: {settings['startmenu_fg']};
                border: 1px solid {settings['taskbar_hover']};
                border-radius: {settings['border_radius']}px;
                padding: 4px;
            }}
            QMenu::item:selected {{
                background: {settings['taskbar_accent']};
                color: #11111b;
            }}
            QPushButton {{
                background: {settings['taskbar_hover']};
                color: {settings['taskbar_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 4px 10px;
                font-size: {settings['font_size']}px;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_active']};
            }}
        """)

    # -- model --------------------------------------------------------------

    def _setup_model(self):
        self.fs_model = QFileSystemModel()
        self.fs_model.setRootPath("/")
        self.fs_model.setFilter(QDir.Filter.AllEntries | QDir.Filter.NoDotAndDotDot | QDir.Filter.Hidden)

    # -- UI -----------------------------------------------------------------

    def _build_ui(self):
        central = QWidget()
        self.setCentralWidget(central)
        layout = QVBoxLayout(central)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)

        # Toolbar
        toolbar = QToolBar()
        toolbar.setMovable(False)
        toolbar.setIconSize(self.iconSize())

        self.btn_back = QPushButton()
        self.btn_back.setIcon(make_arrow_icon("left", settings["taskbar_fg"], 14))
        self.btn_back.setToolTip("Back")
        self.btn_back.setAccessibleName("Back")
        self.btn_back.setFixedSize(32, 28)
        self.btn_back.clicked.connect(self._go_back)
        toolbar.addWidget(self.btn_back)

        self.btn_forward = QPushButton()
        self.btn_forward.setIcon(make_arrow_icon("right", settings["taskbar_fg"], 14))
        self.btn_forward.setToolTip("Forward")
        self.btn_forward.setAccessibleName("Forward")
        self.btn_forward.setFixedSize(32, 28)
        self.btn_forward.clicked.connect(self._go_forward)
        toolbar.addWidget(self.btn_forward)

        self.btn_up = QPushButton()
        self.btn_up.setIcon(make_arrow_icon("up", settings["taskbar_fg"], 14))
        self.btn_up.setToolTip("Parent directory")
        self.btn_up.setAccessibleName("Parent directory")
        self.btn_up.setFixedSize(32, 28)
        self.btn_up.clicked.connect(self._go_up)
        toolbar.addWidget(self.btn_up)

        self.btn_home = QPushButton()
        self.btn_home.setIcon(make_home_icon(settings["taskbar_fg"], 14))
        self.btn_home.setToolTip("Home")
        self.btn_home.setAccessibleName("Home")
        self.btn_home.setFixedSize(32, 28)
        self.btn_home.clicked.connect(self._go_home)
        toolbar.addWidget(self.btn_home)

        toolbar.addSeparator()

        self.address_bar = QLineEdit()
        self.address_bar.returnPressed.connect(self._on_address_bar_return)
        toolbar.addWidget(self.address_bar)

        layout.addWidget(toolbar)

        # Tree view (main content)
        self.tree_view = QTreeView()
        self.tree_view.setModel(self.fs_model)
        self.tree_view.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.tree_view.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.tree_view.customContextMenuRequested.connect(self._show_context_menu)
        self.tree_view.doubleClicked.connect(self._on_double_click)

        # Hide less useful columns by default (keep Name, Size, Type, Date Modified)
        header = self.tree_view.header()
        header.setStretchLastSection(True)
        self.tree_view.setColumnWidth(0, 300)

        layout.addWidget(self.tree_view, stretch=1)

        # Status bar
        self.status_bar = QStatusBar()
        self.setStatusBar(self.status_bar)

    # -- navigation ---------------------------------------------------------

    def _navigate_to(self, path: str, add_history: bool = True):
        if not os.path.isdir(path):
            return
        self._current_path = os.path.abspath(path)
        self.address_bar.setText(self._current_path)
        index = self.fs_model.index(self._current_path)
        self.tree_view.setRootIndex(index)

        if add_history:
            # Truncate any forward history when navigating to a new location.
            self._history = self._history[: self._history_pos + 1]
            self._history.append(self._current_path)
            self._history_pos = len(self._history) - 1

        self._update_nav_buttons()
        self._update_status()

    def _go_back(self):
        if self._history_pos > 0:
            self._history_pos -= 1
            self._navigate_to(self._history[self._history_pos], add_history=False)

    def _go_forward(self):
        if self._history_pos < len(self._history) - 1:
            self._history_pos += 1
            self._navigate_to(self._history[self._history_pos], add_history=False)

    def _go_up(self):
        parent = os.path.dirname(self._current_path)
        if parent != self._current_path:
            self._navigate_to(parent)

    def _go_home(self):
        self._navigate_to(os.path.expanduser("~"))

    def _on_address_bar_return(self):
        path = self.address_bar.text().strip()
        if os.path.isdir(path):
            self._navigate_to(path)
        else:
            self.status_bar.showMessage(f"Not a directory: {path}", 3000)

    def _on_double_click(self, index: QModelIndex):
        path = self.fs_model.filePath(index)
        if os.path.isdir(path):
            self._navigate_to(path)
        else:
            # Open file with xdg-open
            try:
                subprocess.Popen(["xdg-open", path], start_new_session=True,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            except Exception as e:
                self.status_bar.showMessage(f"Could not open file: {e}", 3000)

    def _update_nav_buttons(self):
        self.btn_back.setEnabled(self._history_pos > 0)
        self.btn_forward.setEnabled(self._history_pos < len(self._history) - 1)
        self.btn_up.setEnabled(self._current_path != "/")

    def _update_status(self):
        try:
            items = os.listdir(self._current_path)
            self.status_bar.showMessage(f"{len(items)} items")
        except OSError:
            self.status_bar.showMessage("Unable to read directory")

    # -- context menu -------------------------------------------------------

    def _show_context_menu(self, position):
        menu = QMenu(self)
        indexes = self.tree_view.selectedIndexes()
        # Only consider column-0 indexes (the filename column)
        selected_paths = list({self.fs_model.filePath(i) for i in indexes if i.column() == 0})

        if selected_paths:
            path = selected_paths[0]

            open_action = menu.addAction("Open")
            open_action.triggered.connect(lambda: self._on_double_click(indexes[0]))

            if os.path.isfile(path):
                open_with = menu.addAction("Open with…")
                open_with.setEnabled(False)  # placeholder for future

            menu.addSeparator()

            rename_action = menu.addAction("Rename")
            rename_action.triggered.connect(lambda: self._rename_item(path))

            delete_action = menu.addAction("Delete")
            delete_action.triggered.connect(lambda: self._delete_items(selected_paths))

            menu.addSeparator()

            props_action = menu.addAction("Properties")
            props_action.triggered.connect(lambda: self._show_properties(path))

        else:
            new_folder = menu.addAction("New Folder")
            new_folder.triggered.connect(self._create_folder)

            menu.addSeparator()

            refresh_action = menu.addAction("Refresh")
            refresh_action.triggered.connect(lambda: self._navigate_to(self._current_path, add_history=False))

        menu.exec(self.tree_view.viewport().mapToGlobal(position))

    def _rename_item(self, path: str):
        old_name = os.path.basename(path)
        new_name, ok = QInputDialog.getText(self, "Rename", "New name:", text=old_name)
        if ok and new_name and new_name != old_name:
            new_path = os.path.join(os.path.dirname(path), new_name)
            try:
                os.rename(path, new_path)
            except OSError as e:
                QMessageBox.warning(self, "Rename Error", str(e))

    def _delete_items(self, paths: list[str]):
        names = [os.path.basename(p) for p in paths]
        reply = QMessageBox.question(
            self, "Confirm Delete",
            f"Delete {len(names)} item(s)?\n\n" + "\n".join(names[:10]),
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
        )
        if reply == QMessageBox.StandardButton.Yes:
            for p in paths:
                try:
                    if os.path.isdir(p):
                        shutil.rmtree(p)
                    else:
                        os.remove(p)
                except OSError as e:
                    QMessageBox.warning(self, "Delete Error", str(e))

    def _create_folder(self):
        name, ok = QInputDialog.getText(self, "New Folder", "Folder name:")
        if ok and name:
            new_path = os.path.join(self._current_path, name)
            try:
                os.makedirs(new_path, exist_ok=True)
            except OSError as e:
                QMessageBox.warning(self, "Error", str(e))

    def _show_properties(self, path: str):
        info = QFileInfo(path)
        size = info.size()
        msg = (
            f"Name: {info.fileName()}\n"
            f"Path: {info.absoluteFilePath()}\n"
            f"Size: {size:,} bytes\n"
            f"Type: {'Directory' if info.isDir() else info.suffix() or 'File'}\n"
            f"Modified: {info.lastModified().toString()}\n"
            f"Readable: {info.isReadable()}  Writable: {info.isWritable()}"
        )
        QMessageBox.information(self, "Properties", msg)


def launch_file_manager(start_path: str = None):
    """Convenience launcher — can be called from session or start menu."""
    fm = FileManager(start_path)
    fm.show()
    return fm


def main() -> int:
    """Standalone entry point used by the .desktop file."""
    app = QApplication(sys.argv)
    window = launch_file_manager(sys.argv[1] if len(sys.argv) > 1 else None)
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
