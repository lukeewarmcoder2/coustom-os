#!/usr/bin/env python3
"""
Coustom OS — Live-to-Disk Installer Wizard (Phase 4.4).

PyQt6 frontend around ``/usr/local/sbin/coustom-install``. Collects disk,
account, hostname, timezone, and confirmation inputs, then streams live
``@@PROGRESS`` updates from the root backend script.

Pass ``--dry-run`` to step through the wizard and run backend validation
without erasing any disk.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from PyQt6.QtCore import QProcess, Qt, QTimer
from PyQt6.QtGui import QColor, QPalette
from PyQt6.QtWidgets import (
    QApplication, QCheckBox, QComboBox, QFormLayout, QHBoxLayout,
    QHeaderView, QLabel, QLineEdit, QMessageBox, QProgressBar,
    QPushButton, QTableWidget, QTableWidgetItem, QTextEdit,
    QVBoxLayout, QWizard, QWizardPage,
)

from config import settings
from icons import make_eye_icon

_USERNAME_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,31}$")
_HOSTNAME_RE = re.compile(r"^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?$")
_RESERVED_USERS = frozenset({
    "root", "daemon", "bin", "sys", "sync", "games", "man", "lp", "mail",
    "news", "uucp", "proxy", "www-data", "backup", "list", "irc", "gnats",
    "nobody",
})
_MIN_DISK_BYTES = 8 * 1024 * 1024 * 1024
_DEFAULT_BACKEND = Path("/usr/local/sbin/coustom-install")
_REPO_BACKEND = Path(__file__).resolve().parent.parent / "tools" / "installer" / "coustom-install.sh"
_CONFIRM_TOKEN = "YES_ERASE_DISK"


def find_backend() -> Path | None:
    if _DEFAULT_BACKEND.is_file():
        return _DEFAULT_BACKEND
    if _REPO_BACKEND.is_file():
        return _REPO_BACKEND
    return None


def detect_boot_mode() -> str:
    return "uefi" if os.path.isdir("/sys/firmware/efi/efivars") else "bios"


def detect_default_timezone() -> str:
    tz_file = Path("/etc/timezone")
    if tz_file.is_file():
        try:
            tz = tz_file.read_text(encoding="utf-8").strip()
            if tz and (Path("/usr/share/zoneinfo") / tz).is_file():
                return tz
        except OSError:
            pass
    return "UTC"


def attach_password_toggle(line_edit: QLineEdit) -> None:
    """Add a trailing vector eye icon that toggles password echo mode."""
    fg = settings["taskbar_fg"]
    action = line_edit.addAction(
        make_eye_icon(False, fg, 14),
        QLineEdit.ActionPosition.TrailingPosition,
    )
    action.setToolTip("Show password")

    def toggle():
        showing = line_edit.echoMode() == QLineEdit.EchoMode.Normal
        line_edit.setEchoMode(
            QLineEdit.EchoMode.Password if showing else QLineEdit.EchoMode.Normal
        )
        action.setIcon(make_eye_icon(not showing, fg, 14))
        action.setToolTip("Show password" if showing else "Hide password")

    action.triggered.connect(toggle)


def is_caps_lock_on() -> bool:
    """Best-effort X11 Caps Lock check; returns False when unavailable."""
    try:
        from Xlib import display as xdisplay
        dpy = xdisplay.Display()
        try:
            return bool(dpy.get_keyboard_control().led_mask & 1)
        finally:
            dpy.close()
    except Exception:
        return False


def password_strength_hint(pw: str) -> str:
    if not pw:
        return ""
    if len(pw) < 6:
        return "Note: short password (6+ characters recommended)."
    return ""


def list_installable_disks() -> list[dict]:
    """Query ``lsblk`` for whole block disks and flag unsafe live/mounted ones."""
    if not shutil.which("lsblk"):
        return []
    try:
        raw = subprocess.check_output(
            ["lsblk", "-J", "-b", "-o", "NAME,PATH,TYPE,SIZE,MODEL,TRAN,RO,MOUNTPOINTS"],
            text=True,
            stderr=subprocess.DEVNULL,
            timeout=5.0,
        )
        data = json.loads(raw)
    except Exception:
        return []

    def collect_mounts(node: dict) -> list[str]:
        mounts = [m for m in (node.get("mountpoints") or []) if m]
        for child in node.get("children") or []:
            mounts.extend(collect_mounts(child))
        return mounts

    disks: list[dict] = []
    for node in data.get("blockdevices") or []:
        if node.get("type") != "disk":
            continue
        size = int(node.get("size") or 0)
        mounts = collect_mounts(node)
        reason = ""
        if node.get("ro"):
            reason = "Read-only"
        elif any(m == "/" or m.startswith("/run/live") for m in mounts):
            reason = "Live/root disk"
        elif mounts:
            reason = f"Mounted ({', '.join(mounts[:2])})"
        elif size < _MIN_DISK_BYTES:
            reason = "Too small (< 8 GiB)"

        disks.append({
            "path": str(node.get("path") or f"/dev/{node.get('name', '')}"),
            "model": str(node.get("model") or "Generic Disk").strip(),
            "tran": str(node.get("tran") or "").strip(),
            "size_bytes": size,
            "size_label": f"{size / (1024 ** 3):.1f} GiB",
            "blocked_reason": reason,
        })
    return disks


def list_timezones() -> list[str]:
    base = Path("/usr/share/zoneinfo")
    if not base.is_dir():
        return ["UTC"]
    zones = {"UTC"}
    for region in ("Africa", "America", "Antarctica", "Asia", "Atlantic", "Australia", "Europe", "Indian", "Pacific"):
        rdir = base / region
        if not rdir.is_dir():
            continue
        for entry in rdir.rglob("*"):
            if entry.is_file():
                zones.add(str(entry.relative_to(base)))
    return sorted(zones)


def validate_account(username: str, hostname: str, pw1: str, pw2: str) -> str:
    """Return an error message string, or '' when all account fields are valid."""
    if not _USERNAME_RE.match(username):
        return "Username must start with a lowercase letter or '_' (max 32 chars, a-z, 0-9, '_', '-')."
    if username in _RESERVED_USERS or username.startswith("systemd-"):
        return f"Username '{username}' is reserved."
    if not _HOSTNAME_RE.match(hostname):
        return "Hostname must be a valid alphanumeric label (hyphens allowed inside)."
    if not pw1:
        return "Password cannot be empty."
    if pw1 != pw2:
        return "Passwords do not match."
    return ""


class WelcomePage(QWizardPage):
    def __init__(self, dry_run: bool, parent=None):
        super().__init__(parent)
        self.setTitle("Install Coustom OS")
        self.setSubTitle("Copy this live system onto an internal or virtual disk.")

        layout = QVBoxLayout(self)
        layout.setSpacing(12)

        mode = detect_boot_mode().upper()
        info = QLabel(
            f"This wizard partitions a chosen disk with GPT (BIOS boot + 512 MiB EFI + ext4 root), "
            f"installs the desktop system, creates your user account, and configures GRUB.\n\n"
            f"Detected firmware mode: {mode}\n"
            f"Minimum disk size: 8 GiB"
        )
        info.setWordWrap(True)
        layout.addWidget(info)

        warn = QLabel(
            "Warning: All data on the disk you select will be permanently erased."
            if not dry_run
            else "Dry-run mode is active: validation will run without erasing any disk."
        )
        warn.setWordWrap(True)
        warn.setStyleSheet(
            f"color: {'#f38ba8' if not dry_run else '#a6e3a1'}; font-weight: bold; padding-top: 8px;"
        )
        layout.addWidget(warn)
        layout.addStretch(1)


class DiskPage(QWizardPage):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setTitle("Select Target Disk")
        self.setSubTitle("Choose the whole disk where Coustom OS will be installed.")
        self._disks: list[dict] = []

        layout = QVBoxLayout(self)
        top = QHBoxLayout()
        top.addStretch(1)
        self.refresh_btn = QPushButton("Refresh Disks")
        self.refresh_btn.clicked.connect(self.refresh)
        top.addWidget(self.refresh_btn)
        layout.addLayout(top)

        self.table = QTableWidget(0, 5)
        self.table.setHorizontalHeaderLabels(["Device", "Model", "Size", "Bus", "Status"])
        self.table.setSelectionBehavior(QTableWidget.SelectionBehavior.SelectRows)
        self.table.setSelectionMode(QTableWidget.SelectionMode.SingleSelection)
        self.table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Stretch)
        self.table.verticalHeader().setVisible(False)
        self.table.itemSelectionChanged.connect(self.completeChanged)
        layout.addWidget(self.table, stretch=1)

        self.note = QLabel("")
        self.note.setStyleSheet("color: #f38ba8;")
        layout.addWidget(self.note)

        self.refresh()

    def refresh(self):
        self._disks = list_installable_disks()
        self.table.setRowCount(len(self._disks))
        for row, disk in enumerate(self._disks):
            status = disk["blocked_reason"] or "Available"
            vals = [disk["path"], disk["model"], disk["size_label"], disk["tran"] or "-", status]
            for col, val in enumerate(vals):
                item = QTableWidgetItem(val)
                if disk["blocked_reason"]:
                    item.setForeground(Qt.GlobalColor.gray)
                self.table.setItem(row, col, item)
        self.note.setText("" if self._disks else "No disks detected via lsblk.")
        self.completeChanged.emit()

    def selected_disk(self) -> dict | None:
        row = self.table.currentRow()
        if 0 <= row < len(self._disks):
            return self._disks[row]
        return None

    def isComplete(self) -> bool:
        disk = self.selected_disk()
        if disk is None:
            self.note.setText("Select a target disk to continue.")
            return False
        if disk["blocked_reason"]:
            self.note.setText(f"Cannot install to {disk['path']}: {disk['blocked_reason']}.")
            return False
        self.note.setText("")
        return True


class AccountPage(QWizardPage):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setTitle("User Account & Hostname")
        self.setSubTitle("Create the login account for the installed system.")

        layout = QVBoxLayout(self)
        form = QFormLayout()
        form.setSpacing(10)

        self.fullname_edit = QLineEdit()
        self.fullname_edit.setPlaceholderText("Optional display name")
        form.addRow("Full name:", self.fullname_edit)

        self.username_edit = QLineEdit()
        self.username_edit.setPlaceholderText("e.g. alice")
        self.username_edit.textChanged.connect(self.completeChanged)
        form.addRow("Username:", self.username_edit)

        self.pw1_edit = QLineEdit()
        self.pw1_edit.setEchoMode(QLineEdit.EchoMode.Password)
        attach_password_toggle(self.pw1_edit)
        self.pw1_edit.textChanged.connect(self.completeChanged)
        form.addRow("Password:", self.pw1_edit)

        self.pw2_edit = QLineEdit()
        self.pw2_edit.setEchoMode(QLineEdit.EchoMode.Password)
        attach_password_toggle(self.pw2_edit)
        self.pw2_edit.textChanged.connect(self.completeChanged)
        form.addRow("Confirm password:", self.pw2_edit)

        self.hostname_edit = QLineEdit("coustom-os")
        self.hostname_edit.textChanged.connect(self.completeChanged)
        form.addRow("Hostname:", self.hostname_edit)

        self.timezone_combo = QComboBox()
        self.timezone_combo.addItems(list_timezones())
        default_tz = detect_default_timezone()
        idx = self.timezone_combo.findText(default_tz)
        if idx < 0:
            idx = self.timezone_combo.findText("UTC")
        if idx >= 0:
            self.timezone_combo.setCurrentIndex(idx)
        form.addRow("Timezone:", self.timezone_combo)

        self.autologin_check = QCheckBox("Log in automatically on boot (tty1)")
        form.addRow("", self.autologin_check)

        self.encrypt_check = QCheckBox("Encrypt root disk with LUKS2 (AES-256-XTS + Argon2id)")
        self.encrypt_check.toggled.connect(self._toggle_luks_fields)
        form.addRow("", self.encrypt_check)

        self.luks_pw1_label = QLabel("Disk passphrase:")
        self.luks_pw1_edit = QLineEdit()
        self.luks_pw1_edit.setEchoMode(QLineEdit.EchoMode.Password)
        attach_password_toggle(self.luks_pw1_edit)
        self.luks_pw1_edit.textChanged.connect(self.completeChanged)
        form.addRow(self.luks_pw1_label, self.luks_pw1_edit)

        self.luks_pw2_label = QLabel("Confirm passphrase:")
        self.luks_pw2_edit = QLineEdit()
        self.luks_pw2_edit.setEchoMode(QLineEdit.EchoMode.Password)
        attach_password_toggle(self.luks_pw2_edit)
        self.luks_pw2_edit.textChanged.connect(self.completeChanged)
        form.addRow(self.luks_pw2_label, self.luks_pw2_edit)
        self._toggle_luks_fields(False)

        layout.addLayout(form)
        self.hint_lbl = QLabel("")
        self.hint_lbl.setWordWrap(True)
        self.hint_lbl.setStyleSheet("color: #f9e2af;")
        layout.addWidget(self.hint_lbl)

        self.caps_lbl = QLabel("")
        self.caps_lbl.setStyleSheet("color: #f9e2af; font-weight: bold;")
        layout.addWidget(self.caps_lbl)

        self.error_lbl = QLabel("")
        self.error_lbl.setWordWrap(True)
        self.error_lbl.setStyleSheet("color: #f38ba8;")
        layout.addWidget(self.error_lbl)
        layout.addStretch(1)

        self._caps_timer = QTimer(self)
        self._caps_timer.setInterval(750)
        self._caps_timer.timeout.connect(self._refresh_caps)

    def initializePage(self):
        self._caps_timer.start()
        self._refresh_caps()

    def cleanupPage(self):
        self._caps_timer.stop()

    def _refresh_caps(self):
        if self.isVisible() and is_caps_lock_on():
            self.caps_lbl.setText("Caps Lock is on.")
        else:
            self.caps_lbl.setText("")

    def validatePage(self) -> bool:
        self._caps_timer.stop()
        return super().validatePage()

    def _toggle_luks_fields(self, enabled: bool):
        self.luks_pw1_label.setVisible(enabled)
        self.luks_pw1_edit.setVisible(enabled)
        self.luks_pw2_label.setVisible(enabled)
        self.luks_pw2_edit.setVisible(enabled)
        self.completeChanged.emit()

    def isComplete(self) -> bool:
        pw1 = self.pw1_edit.text()
        err = validate_account(
            self.username_edit.text().strip(),
            self.hostname_edit.text().strip(),
            pw1,
            self.pw2_edit.text(),
        )
        if not err and self.encrypt_check.isChecked():
            lpw1 = self.luks_pw1_edit.text()
            if not lpw1:
                err = "Disk encryption passphrase cannot be empty."
            elif lpw1 != self.luks_pw2_edit.text():
                err = "Disk encryption passphrases do not match."
        self.error_lbl.setText(err)
        self.hint_lbl.setText("" if err else password_strength_hint(pw1))
        return not err


class ConfirmPage(QWizardPage):
    def __init__(self, disk_page: DiskPage, account_page: AccountPage, dry_run: bool, parent=None):
        super().__init__(parent)
        self.disk_page = disk_page
        self.account_page = account_page
        self.dry_run = dry_run
        self.setTitle("Confirm Installation")
        self.setSubTitle("Review the exact changes before starting.")
        self.setCommitPage(True)
        self.setButtonText(QWizard.WizardButton.CommitButton, "Validate (Dry Run)" if dry_run else "Erase && Install")

        layout = QVBoxLayout(self)
        layout.setSpacing(10)

        self.summary = QLabel("")
        self.summary.setWordWrap(True)
        self.summary.setStyleSheet(
            f"background: {settings['taskbar_hover']}; padding: 10px; border-radius: 6px;"
        )
        layout.addWidget(self.summary)

        self.confirm_prompt = QLabel("")
        self.confirm_prompt.setWordWrap(True)
        self.confirm_prompt.setStyleSheet("color: #f38ba8; font-weight: bold;")
        layout.addWidget(self.confirm_prompt)

        self.confirm_edit = QLineEdit()
        self.confirm_edit.textChanged.connect(self.completeChanged)
        layout.addWidget(self.confirm_edit)

        self.sudo_label = QLabel("Live session sudo password (default on live ISO: coustom):")
        self.sudo_edit = QLineEdit()
        self.sudo_edit.setEchoMode(QLineEdit.EchoMode.Password)
        attach_password_toggle(self.sudo_edit)
        self.sudo_edit.textChanged.connect(self.completeChanged)
        self.caps_lbl = QLabel("")
        self.caps_lbl.setStyleSheet("color: #f9e2af; font-weight: bold;")
        if os.geteuid() != 0 and not dry_run:
            layout.addWidget(self.sudo_label)
            layout.addWidget(self.sudo_edit)
            layout.addWidget(self.caps_lbl)

        self._caps_timer = QTimer(self)
        self._caps_timer.setInterval(750)
        self._caps_timer.timeout.connect(self._refresh_caps)

    def _refresh_caps(self):
        if self.isVisible() and is_caps_lock_on():
            self.caps_lbl.setText("Caps Lock is on.")
        else:
            self.caps_lbl.setText("")

    def cleanupPage(self):
        self._caps_timer.stop()

    def validatePage(self) -> bool:
        self._caps_timer.stop()
        return super().validatePage()

        layout.addStretch(1)

    def initializePage(self):
        disk = self.disk_page.selected_disk() or {}
        path = disk.get("path", "")
        self.confirm_edit.clear()
        self.confirm_edit.setPlaceholderText(path)
        encrypted = self.account_page.encrypt_check.isChecked()
        parts_txt = (
            "GPT — 1 MiB BIOS boot, 512 MiB EFI, 1 GiB /boot, remainder LUKS2 root (AES-256-XTS + Argon2id)"
            if encrypted
            else "GPT — 1 MiB BIOS boot, 512 MiB FAT32 EFI, remainder ext4 root"
        )
        self.summary.setText(
            f"Target disk: {path} ({disk.get('model', '')}, {disk.get('size_label', '')})\n"
            f"Boot mode: {detect_boot_mode().upper()}\n"
            f"Encryption: {'LUKS2 (AES-256-XTS + Argon2id)' if encrypted else 'none'}\n"
            f"Partitions: {parts_txt}\n"
            f"User: {self.account_page.username_edit.text().strip()} "
            f"(autologin: {'yes' if self.account_page.autologin_check.isChecked() else 'no'})\n"
            f"Hostname: {self.account_page.hostname_edit.text().strip()}\n"
            f"Timezone: {self.account_page.timezone_combo.currentText()}"
        )
        self.confirm_prompt.setText(
            f"Type {path} below to confirm erasing all data on that disk:"
            if not self.dry_run
            else f"Type {path} below to run dry-run validation:"
        )
        if os.geteuid() != 0 and not self.dry_run:
            self._caps_timer.start()
            self._refresh_caps()
        self.completeChanged.emit()

    def isComplete(self) -> bool:
        disk = self.disk_page.selected_disk() or {}
        path = disk.get("path", "")
        if not path or self.confirm_edit.text().strip() != path:
            return False
        if os.geteuid() != 0 and not self.dry_run and not self.sudo_edit.text():
            return False
        return True


class InstallPage(QWizardPage):
    def __init__(
        self,
        disk_page: DiskPage,
        account_page: AccountPage,
        confirm_page: ConfirmPage,
        dry_run: bool,
        parent=None,
    ):
        super().__init__(parent)
        self.disk_page = disk_page
        self.account_page = account_page
        self.confirm_page = confirm_page
        self.dry_run = dry_run
        self._proc: QProcess | None = None
        self._pw_path: str | None = None
        self._luks_pw_path: str | None = None
        self._done = False
        self._ok = False
        self._raw_output = ""

        self.setTitle("Installing Coustom OS")
        self.setSubTitle("Please keep this window open until installation finishes.")

        layout = QVBoxLayout(self)
        self.status_lbl = QLabel("Starting…")
        layout.addWidget(self.status_lbl)

        self.progress = QProgressBar()
        self.progress.setRange(0, 100)
        layout.addWidget(self.progress)

        self.log_view = QTextEdit()
        self.log_view.setReadOnly(True)
        layout.addWidget(self.log_view, stretch=1)

        btn_row = QHBoxLayout()
        btn_row.addStretch(1)
        self.reboot_btn = QPushButton("Reboot Now")
        self.reboot_btn.hide()
        self.reboot_btn.clicked.connect(self._reboot)
        btn_row.addWidget(self.reboot_btn)
        layout.addLayout(btn_row)

    def initializePage(self):
        self._done = False
        self._ok = False
        self._raw_output = ""
        self.reboot_btn.hide()
        self.log_view.clear()
        self.progress.setValue(0)
        self.status_lbl.setStyleSheet(f"color: {settings['taskbar_fg']}; font-weight: normal;")
        self.status_lbl.setText("Starting…")
        wiz = self.wizard()
        if wiz is not None:
            wiz.button(QWizard.WizardButton.CancelButton).setEnabled(False)
            wiz.button(QWizard.WizardButton.BackButton).setEnabled(False)
        self.completeChanged.emit()

        backend = find_backend()
        if backend is None:
            self._finish(False, "Installer backend script (coustom-install) was not found.")
            return

        disk = self.disk_page.selected_disk() or {}
        args = [
            str(backend),
            "--disk", disk.get("path", ""),
            "--username", self.account_page.username_edit.text().strip(),
            "--hostname", self.account_page.hostname_edit.text().strip(),
            "--timezone", self.account_page.timezone_combo.currentText(),
        ]
        fullname = self.account_page.fullname_edit.text().strip()
        if fullname:
            args.extend(["--fullname", fullname])
        if self.account_page.autologin_check.isChecked():
            args.append("--autologin")
        if self.account_page.encrypt_check.isChecked():
            args.append("--encrypt")

        if self.dry_run:
            args.append("--dry-run")
        else:
            fd, pw_path = tempfile.mkstemp(prefix="coustom-pw-")
            os.fchmod(fd, 0o600)
            with os.fdopen(fd, "w", encoding="utf-8") as fh:
                fh.write(self.account_page.pw1_edit.text())
            self._pw_path = pw_path
            args.extend([
                "--password-file", pw_path,
                "--remove-password-file",
                "--confirm", _CONFIRM_TOKEN,
            ])
            if self.account_page.encrypt_check.isChecked():
                lfd, lpw_path = tempfile.mkstemp(prefix="coustom-luks-")
                os.fchmod(lfd, 0o600)
                with os.fdopen(lfd, "w", encoding="utf-8") as fh:
                    fh.write(self.account_page.luks_pw1_edit.text())
                self._luks_pw_path = lpw_path
                args.extend([
                    "--luks-password-file", lpw_path,
                    "--remove-luks-password-file",
                ])

        self._proc = QProcess(self)
        self._proc.setProcessChannelMode(QProcess.ProcessChannelMode.MergedChannels)
        self._proc.readyReadStandardOutput.connect(self._on_output)
        self._proc.finished.connect(self._on_finished)

        if os.geteuid() != 0 and not self.dry_run:
            self._proc.start("sudo", ["-S", "-p", "", *args])
            if not self._proc.waitForStarted(3000):
                self._cleanup_pw()
                self._finish(False, "Could not launch sudo for installation.")
                return
            sudo_pw = self.confirm_page.sudo_edit.text().encode("utf-8") + b"\n"
            self._proc.write(sudo_pw)
            self._proc.closeWriteChannel()
        else:
            self._proc.start(args[0], args[1:])

    def _on_output(self):
        if self._proc is None:
            return
        chunk = bytes(self._proc.readAllStandardOutput()).decode("utf-8", errors="replace")
        self._raw_output += chunk
        for line in chunk.splitlines():
            if line.startswith("@@PROGRESS "):
                parts = line.split(" ", 2)
                if len(parts) >= 3 and parts[1].isdigit():
                    self.progress.setValue(int(parts[1]))
                    self.status_lbl.setText(parts[2])
                    self.log_view.append(f"[{parts[1]}%] {parts[2]}")
                    continue
            self.log_view.append(line)

    def _on_finished(self, exit_code: int, _exit_status):
        self._cleanup_pw()
        if exit_code == 0:
            msg = "Dry-run validation passed." if self.dry_run else "Installation complete. Remove the ISO/USB and reboot."
            self._finish(True, msg)
            if not self.dry_run:
                self.reboot_btn.show()
        else:
            lower = self._raw_output.lower()
            if "sorry, try again" in lower or "incorrect password" in lower or "authentication failure" in lower:
                msg = "Live session sudo password was incorrect (default on live ISO: coustom)."
            else:
                msg = f"Installer exited with code {exit_code}. See log above or /var/log/coustom-install.log."
            self._finish(False, msg)

    def _cleanup_pw(self):
        for attr in ("_pw_path", "_luks_pw_path"):
            p = getattr(self, attr, None)
            if p and os.path.exists(p):
                try:
                    os.unlink(p)
                except OSError:
                    pass
                setattr(self, attr, None)

    def _finish(self, ok: bool, msg: str):
        self._done = True
        self._ok = ok
        self.status_lbl.setText(msg)
        self.status_lbl.setStyleSheet(f"color: {'#a6e3a1' if ok else '#f38ba8'}; font-weight: bold;")
        if ok:
            self.progress.setValue(100)
        wiz = self.wizard()
        if wiz is not None:
            wiz.button(QWizard.WizardButton.CancelButton).setEnabled(not ok)
            wiz.button(QWizard.WizardButton.BackButton).setEnabled(not ok)
        self.completeChanged.emit()

    def _reboot(self):
        try:
            subprocess.Popen(["systemctl", "reboot"], start_new_session=True)
        except OSError as exc:
            QMessageBox.warning(self, "Reboot", f"Could not reboot automatically: {exc}")

    def isComplete(self) -> bool:
        return self._done


class InstallerWizard(QWizard):
    def __init__(self, dry_run: bool = False, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Coustom OS Installer" + (" (Dry Run)" if dry_run else ""))
        self.resize(680, 500)
        self.setWizardStyle(QWizard.WizardStyle.ClassicStyle)
        self._apply_theme()

        welcome = WelcomePage(dry_run)
        disk_page = DiskPage()
        account_page = AccountPage()
        confirm_page = ConfirmPage(disk_page, account_page, dry_run)
        install_page = InstallPage(disk_page, account_page, confirm_page, dry_run)

        self.addPage(welcome)
        self.addPage(disk_page)
        self.addPage(account_page)
        self.addPage(confirm_page)
        self.addPage(install_page)

    def _apply_theme(self):
        # Unified Midnight Glass tokens from ui/src/design.hpp (WCAG 2.1 AAA primary).
        bg_canvas = "#131828"
        bg_deep = "#0c0e18"
        bg_card = "#181e31"
        bg_side = "#0f1320"
        fg = "#e4e8f7"
        muted = "#8590b4"
        accent = "#7dcfff"
        accent_alt = "#bb9af7"

        palette = QPalette()
        palette.setColor(QPalette.ColorRole.Window, QColor(bg_canvas))
        palette.setColor(QPalette.ColorRole.WindowText, QColor(fg))
        palette.setColor(QPalette.ColorRole.Base, QColor(bg_deep))
        palette.setColor(QPalette.ColorRole.AlternateBase, QColor(bg_card))
        palette.setColor(QPalette.ColorRole.Text, QColor(fg))
        palette.setColor(QPalette.ColorRole.Button, QColor(bg_card))
        palette.setColor(QPalette.ColorRole.ButtonText, QColor(fg))
        palette.setColor(QPalette.ColorRole.Mid, QColor(bg_side))
        palette.setColor(QPalette.ColorRole.Light, QColor("#2a3352"))
        palette.setColor(QPalette.ColorRole.Highlight, QColor(accent))
        palette.setColor(QPalette.ColorRole.HighlightedText, QColor(bg_deep))
        self.setPalette(palette)
        app = QApplication.instance()
        if app is not None:
            app.setPalette(palette)

        self.setStyleSheet(f"""
            QWizard, QWizardPage {{
                background: {bg_canvas};
                color: {fg};
                font-size: 13px;
            }}
            QLabel {{
                color: {fg};
                background: transparent;
            }}
            QLineEdit, QComboBox, QTableWidget, QTextEdit {{
                background: {bg_deep};
                color: {fg};
                border: 1px solid rgba(255, 255, 255, 28);
                border-radius: 8px;
                padding: 6px 10px;
                selection-background-color: {accent};
                selection-color: {bg_deep};
            }}
            QLineEdit:focus, QComboBox:focus {{
                border: 1px solid {accent};
            }}
            QTableWidget {{
                background: {bg_card};
                border-radius: 12px;
            }}
            QTableWidget::item:selected {{
                background: rgba(125, 207, 255, 42);
                color: {fg};
            }}
            QHeaderView::section {{
                background: {bg_side};
                color: {muted};
                border: none;
                border-bottom: 1px solid rgba(255, 255, 255, 18);
                padding: 6px 8px;
                font-weight: bold;
            }}
            QProgressBar {{
                background: rgba(255, 255, 255, 18);
                color: {fg};
                border: none;
                border-radius: 6px;
                text-align: center;
                height: 18px;
            }}
            QProgressBar::chunk {{
                background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 {accent}, stop:1 {accent_alt});
                border-radius: 6px;
            }}
            QCheckBox {{
                color: {fg};
                spacing: 8px;
            }}
            QPushButton {{
                background: {bg_card};
                color: {fg};
                border: 1px solid rgba(255, 255, 255, 26);
                border-radius: 8px;
                padding: 6px 16px;
            }}
            QPushButton:hover {{
                background: rgba(125, 207, 255, 38);
                border-color: {accent};
            }}
            QPushButton:disabled {{
                background: {bg_side};
                color: {muted};
                border: 1px solid rgba(255, 255, 255, 12);
            }}
        """)


def main() -> int:
    parser = argparse.ArgumentParser(description="Coustom OS Live-to-Disk Installer")
    parser.add_argument("--dry-run", action="store_true", help="Validate without erasing any disk")
    args, qt_args = parser.parse_known_args()
    app = QApplication([sys.argv[0], *qt_args])
    app.setApplicationName("Coustom OS Installer")
    wizard = InstallerWizard(dry_run=args.dry_run)
    wizard.show()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
