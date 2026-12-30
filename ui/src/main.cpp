#include "session.hpp"

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <csignal>

namespace {
void handleSignal(int) {
    if (auto* app = QApplication::instance()) {
        app->quit();
    }
}
}  // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGTERM, handleSignal);
    std::signal(SIGINT, handleSignal);

    QApplication app(argc, argv);
    app.setApplicationName("Coustom OS Shell");
    app.setApplicationVersion("0.2.0");

    QPalette pal;
    pal.setColor(QPalette::Window, QColor("#0c0e18"));
    pal.setColor(QPalette::WindowText, QColor("#e4e8f7"));
    pal.setColor(QPalette::Base, QColor("#141826"));
    pal.setColor(QPalette::Text, QColor("#e4e8f7"));
    pal.setColor(QPalette::Button, QColor("#1c2135"));
    pal.setColor(QPalette::ButtonText, QColor("#e4e8f7"));
    pal.setColor(QPalette::Highlight, QColor("#7dcfff"));
    pal.setColor(QPalette::HighlightedText, QColor("#0c0e18"));
    app.setPalette(pal);

    coustom::ui::ShellSession session;
    session.start();

    return app.exec();
}
