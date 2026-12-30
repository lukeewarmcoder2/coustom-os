#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>
#include <cmath>
#include <stdexcept>

using namespace coustom;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kE  = 2.71828182845904523536;

// Recursive-descent math expression parser (strict precedence, zero eval/shell).
class ExprParser {
public:
    explicit ExprParser(const QString& input) : s(input) {}

    double parse() {
        double v = parseAdd();
        skipWs();
        if (pos < s.size()) throw std::runtime_error("Unexpected token");
        if (!std::isfinite(v)) throw std::runtime_error("Math domain error");
        return v;
    }

private:
    const QString& s;
    qsizetype pos = 0;

    void skipWs() {
        while (pos < s.size() && s[pos].isSpace()) ++pos;
    }

    bool match(QChar c) {
        skipWs();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }

    double parseAdd() {
        double v = parseMul();
        while (true) {
            if (match('+')) v += parseMul();
            else if (match('-')) v -= parseMul();
            else break;
        }
        return v;
    }

    double parseMul() {
        double v = parsePow();
        while (true) {
            if (match('*') || match(QChar(0x00D7))) v *= parsePow();
            else if (match('/') || match(QChar(0x00F7))) {
                const double d = parsePow();
                if (d == 0.0) throw std::runtime_error("Division by zero");
                v /= d;
            } else if (match('%')) {
                const double d = parsePow();
                if (d == 0.0) throw std::runtime_error("Modulo by zero");
                v = std::fmod(v, d);
            } else break;
        }
        return v;
    }

    double parsePow() {
        double base = parseUnary();
        if (match('^')) return std::pow(base, parsePow());  // right-associative
        return base;
    }

    double parseUnary() {
        if (match('-')) return -parseUnary();
        if (match('+')) return parseUnary();
        return parsePrimary();
    }

    double parsePrimary() {
        skipWs();
        if (match('(')) {
            double v = parseAdd();
            if (!match(')')) throw std::runtime_error("Missing ')'");
            return v;
        }
        if (pos < s.size() && (s[pos].isDigit() || s[pos] == '.')) {
            const qsizetype start = pos;
            while (pos < s.size() && (s[pos].isDigit() || s[pos] == '.')) ++pos;
            bool ok = false;
            const double val = s.mid(start, pos - start).toDouble(&ok);
            if (!ok) throw std::runtime_error("Invalid number");
            return val;
        }
        if (pos < s.size() && s[pos].isLetter()) {
            const qsizetype start = pos;
            while (pos < s.size() && s[pos].isLetter()) ++pos;
            const QString id = s.mid(start, pos - start).toLower();
            if (id == "pi") return kPi;
            if (id == "e") return kE;
            if (!match('(')) throw std::runtime_error("Expected '(' after " + id.toStdString());
            const double arg = parseAdd();
            if (!match(')')) throw std::runtime_error("Missing ')'");
            if (id == "sin") return std::sin(arg);
            if (id == "cos") return std::cos(arg);
            if (id == "tan") return std::tan(arg);
            if (id == "sqrt") {
                if (arg < 0.0) throw std::runtime_error("Negative sqrt");
                return std::sqrt(arg);
            }
            if (id == "ln") {
                if (arg <= 0.0) throw std::runtime_error("Domain error");
                return std::log(arg);
            }
            if (id == "log") {
                if (arg <= 0.0) throw std::runtime_error("Domain error");
                return std::log10(arg);
            }
            if (id == "abs") return std::abs(arg);
            throw std::runtime_error("Unknown function");
        }
        throw std::runtime_error("Syntax error");
    }
};

class CalcWindow : public QWidget {
public:
    CalcWindow() {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        setStyleSheet(design::appStyleSheet(cfg.accent));
        setWindowTitle("Calculator — Coustom OS");
        setWindowIcon(icons::calculator(32));
        setFixedSize(560, 460);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(16, 16, 16, 16);
        root->setSpacing(14);

        auto* left = new QVBoxLayout();
        left->setSpacing(10);

        // Display card
        auto* dispCard = new QFrame();
        dispCard->setObjectName("Card");
        auto* dLay = new QVBoxLayout(dispCard);
        dLay->setContentsMargins(14, 12, 14, 12);
        dLay->setSpacing(4);
        m_preview = new QLabel("");
        m_preview->setObjectName("Muted");
        m_preview->setAlignment(Qt::AlignRight);
        dLay->addWidget(m_preview);
        m_input = new QLineEdit();
        m_input->setAlignment(Qt::AlignRight);
        m_input->setPlaceholderText("0");
        m_input->setStyleSheet("background: transparent; border: none; font-size: 28px; font-weight: 700; padding: 2px 0;");
        connect(m_input, &QLineEdit::returnPressed, this, [this]() { evaluate(); });
        dLay->addWidget(m_input);
        left->addWidget(dispCard);

        // 5x5 keypad grid (exact 4px spacing base)
        auto* grid = new QGridLayout();
        grid->setSpacing(8);
        const QString keys[5][5] = {
            {"sin(", "cos(", "tan(", "sqrt(", "AC"},
            {"ln(",  "log(", "pi",   "(",     ")"},
            {"7",    "8",    "9",    "/",     "⌫"},
            {"4",    "5",    "6",    "*",     "^"},
            {"1",    "2",    "3",    "-",     "+"},
        };
        for (int r = 0; r < 5; ++r) {
            for (int c = 0; c < 5; ++c) {
                const QString k = keys[r][c];
                auto* b = makeKey(k);
                grid->addWidget(b, r, c);
            }
        }
        left->addLayout(grid);

        auto* bot = new QHBoxLayout();
        bot->setSpacing(8);
        bot->addWidget(makeKey("0"), 2);
        bot->addWidget(makeKey("."), 1);
        bot->addWidget(makeKey("%"), 1);
        auto* eq = new QPushButton("=");
        eq->setObjectName("Primary");
        eq->setFixedHeight(44);
        eq->setStyleSheet("font-size: 18px; font-weight: 700; border-radius: 10px;");
        eq->setCursor(Qt::PointingHandCursor);
        connect(eq, &QPushButton::clicked, this, [this]() { evaluate(); });
        bot->addWidget(eq, 2);
        left->addLayout(bot);

        root->addLayout(left, 3);

        // History tape
        auto* tapeCard = new QFrame();
        tapeCard->setObjectName("Card");
        auto* tLay = new QVBoxLayout(tapeCard);
        tLay->setContentsMargins(12, 12, 12, 12);
        tLay->setSpacing(8);
        auto* tHead = new QHBoxLayout();
        auto* tl = new QLabel("HISTORY");
        tl->setObjectName("Overline");
        tHead->addWidget(tl);
        tHead->addStretch(1);
        auto* clr = new QPushButton("Clear");
        clr->setObjectName("Ghost");
        connect(clr, &QPushButton::clicked, this, [this]() { m_history->clear(); });
        tHead->addWidget(clr);
        tLay->addLayout(tHead);

        m_history = new QListWidget();
        m_history->setStyleSheet("background: transparent; border: none;");
        connect(m_history, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
            m_input->setText(item->text().section(" = ", 0, 0));
        });
        tLay->addWidget(m_history, 1);
        root->addWidget(tapeCard, 2);
    }

private:
    QPushButton* makeKey(const QString& label) {
        auto* b = new QPushButton(label);
        b->setFixedHeight(44);
        b->setCursor(Qt::PointingHandCursor);
        if (label == "AC" || label == "⌫") {
            b->setObjectName("Danger");
        } else if (QString("/*-+=^%").contains(label)) {
            b->setStyleSheet("background: rgba(125,207,255,34); color: #7dcfff; border: 1px solid rgba(125,207,255,80); font-size: 15px; font-weight: 700; border-radius: 10px;");
        } else {
            b->setStyleSheet("font-size: 14px; font-weight: 600; border-radius: 10px;");
        }
        connect(b, &QPushButton::clicked, this, [this, label]() {
            if (label == "AC") { m_input->clear(); m_preview->clear(); }
            else if (label == "⌫") m_input->backspace();
            else m_input->insert(label);
            m_input->setFocus();
        });
        return b;
    }

    void evaluate() {
        const QString expr = m_input->text().trimmed();
        if (expr.isEmpty()) return;
        try {
            ExprParser parser(expr);
            const double val = parser.parse();
            const QString res = QString::number(val, 'g', 12);
            m_preview->setText(expr + " =");
            m_history->insertItem(0, expr + " = " + res);
            m_input->setText(res);
        } catch (const std::exception& ex) {
            m_preview->setText(QString::fromLatin1(ex.what()));
        }
    }

    QLabel* m_preview = nullptr;
    QLineEdit* m_input = nullptr;
    QListWidget* m_history = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Calculator");
    CalcWindow win;
    win.show();
    return app.exec();
}
