#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>
#include <cmath>
#include <stdexcept>

using namespace coustom;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kE  = 2.71828182845904523536;

// Recursive-descent math parser (strict precedence, zero eval/shell).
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
    void skipWs() { while (pos < s.size() && s[pos].isSpace()) ++pos; }
    bool match(QChar c) { skipWs(); if (pos < s.size() && s[pos] == c) { ++pos; return true; } return false; }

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
        if (match('^')) return std::pow(base, parsePow());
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
            if (id == "sqrt") { if (arg < 0.0) throw std::runtime_error("Negative sqrt"); return std::sqrt(arg); }
            if (id == "ln")   { if (arg <= 0.0) throw std::runtime_error("Domain error"); return std::log(arg); }
            if (id == "log")  { if (arg <= 0.0) throw std::runtime_error("Domain error"); return std::log10(arg); }
            if (id == "abs")  return std::abs(arg);
            throw std::runtime_error("Unknown function");
        }
        throw std::runtime_error("Syntax error");
    }
};

// Tactile sculpted keycap button with physical specular top bevel & subtle bottom lip.
enum class KeyKind { Digit, Sci, Op, Danger, Equals };

class KeycapButton : public QPushButton {
public:
    KeycapButton(const QString& label, KeyKind kind) : QPushButton(label), m_kind(kind) {
        setFixedHeight(46);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -1.5);
        const qreal rad = 12.0;

        // Grounded drop shadow lip
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(4, 6, 12, isDown() ? 40 : 120));
        p.drawRoundedRect(r.adjusted(0, isDown() ? 0.5 : 2.0, 0, isDown() ? 0.5 : 2.0), rad, rad);

        QColor top, bot, fg, rim;
        switch (m_kind) {
            case KeyKind::Digit:
                top = underMouse() ? QColor("#303b60") : QColor("#262f4d");
                bot = underMouse() ? QColor("#242c47") : QColor("#1b2138");
                fg = QColor(design::kFgPrimary);
                rim = QColor(255, 255, 255, underMouse() ? 58 : 30);
                break;
            case KeyKind::Sci:
                top = underMouse() ? QColor("#252d48") : QColor("#1b2136");
                bot = underMouse() ? QColor("#1a2034") : QColor("#131828");
                fg = QColor(design::kFgSecondary);
                rim = QColor(255, 255, 255, underMouse() ? 48 : 22);
                break;
            case KeyKind::Op:
                top = underMouse() ? QColor(125, 207, 255, 68) : QColor(125, 207, 255, 42);
                bot = underMouse() ? QColor(125, 207, 255, 40) : QColor(125, 207, 255, 22);
                fg = QColor(design::kAccent);
                rim = QColor(125, 207, 255, underMouse() ? 150 : 95);
                break;
            case KeyKind::Danger:
                top = underMouse() ? QColor(247, 118, 142, 72) : QColor(247, 118, 142, 42);
                bot = underMouse() ? QColor(247, 118, 142, 40) : QColor(247, 118, 142, 22);
                fg = QColor(design::kDanger);
                rim = QColor(247, 118, 142, underMouse() ? 150 : 95);
                break;
            case KeyKind::Equals:
                top = QColor("#8bd7ff");
                bot = QColor("#a98ff4");
                fg = QColor(design::kBgDeep);
                rim = QColor(255, 255, 255, 130);
                break;
        }
        const QRectF face = isDown() ? r.adjusted(0, 1.2, 0, 1.2) : r;
        QLinearGradient bg(0, face.top(), 0, face.bottom());
        bg.setColorAt(0.0, top);
        bg.setColorAt(1.0, bot);
        p.setBrush(bg);
        p.setPen(QPen(rim, 1.0));
        p.drawRoundedRect(face, rad, rad);

        // Top inner specular highlight bevel
        p.setPen(QPen(QColor(255, 255, 255, m_kind == KeyKind::Equals ? 95 : 38), 1.0));
        p.drawLine(QPointF(face.left() + rad, face.top() + 1.0),
                   QPointF(face.right() - rad, face.top() + 1.0));

        QFont f = p.font();
        f.setPixelSize(m_kind == KeyKind::Sci ? 12 : (m_kind == KeyKind::Equals ? 20 : (m_kind == KeyKind::Op ? 17 : 15)));
        f.setWeight(m_kind == KeyKind::Sci ? QFont::Medium : QFont::DemiBold);
        p.setFont(f);
        p.setPen(fg);
        p.drawText(face, Qt::AlignCenter, text());
    }

private:
    KeyKind m_kind;
};

class CalcWindow : public QWidget {
public:
    CalcWindow() {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        setStyleSheet(design::appStyleSheet(cfg.accent));
        setWindowTitle("Calculator — Coustom OS");
        setWindowIcon(icons::calculator(32));
        // Golden Ratio split: 356 / 220 = 1.618 (phi)
        setFixedSize(624, 492);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(18, 18, 18, 18);
        root->setSpacing(14);

        auto* left = new QVBoxLayout();
        left->setSpacing(10);

        // Recessed OLED glass display well
        auto* dispWell = new design::GlassCard(16);
        dispWell->setTint(QColor("#0a0d16"), QColor("#0e1220"));
        auto* dLay = new QVBoxLayout(dispWell);
        dLay->setContentsMargins(16, 12, 16, 12);
        dLay->setSpacing(4);

        auto* topRow = new QHBoxLayout();
        m_preview = new QLabel("");
        m_preview->setStyleSheet("color: #8b95b8; font-size: 12px;");
        topRow->addWidget(m_preview, 1);
        auto* copyBtn = new QPushButton("Copy");
        copyBtn->setObjectName("Ghost");
        copyBtn->setCursor(Qt::PointingHandCursor);
        copyBtn->setStyleSheet("color: #8b95b8; font-size: 11px; padding: 2px 8px; border-radius: 6px; border: 1px solid rgba(255,255,255,18);");
        connect(copyBtn, &QPushButton::clicked, this, [this]() {
            if (auto* cb = QApplication::clipboard()) cb->setText(m_input->text());
            m_preview->setText("Copied to clipboard");
        });
        topRow->addWidget(copyBtn);
        dLay->addLayout(topRow);

        m_input = new QLineEdit();
        m_input->setAlignment(Qt::AlignRight);
        m_input->setPlaceholderText("0");
        m_input->setStyleSheet("background: transparent; border: none; font-size: 32px; font-weight: 700; color: #e8ecf8; padding: 2px 0;");
        connect(m_input, &QLineEdit::returnPressed, this, [this]() { evaluate(); });
        dLay->addWidget(m_input);
        left->addWidget(dispWell);

        auto* grid = new QGridLayout();
        grid->setSpacing(8);
        struct Spec { QString label; KeyKind kind; };
        const Spec rows[5][5] = {
            {{"sin(", KeyKind::Sci}, {"cos(", KeyKind::Sci}, {"tan(", KeyKind::Sci}, {"sqrt(", KeyKind::Sci}, {"AC", KeyKind::Danger}},
            {{"ln(",  KeyKind::Sci}, {"log(", KeyKind::Sci}, {"pi",   KeyKind::Sci}, {"(",     KeyKind::Sci},  {")",  KeyKind::Sci}},
            {{"7", KeyKind::Digit},  {"8", KeyKind::Digit},  {"9", KeyKind::Digit},  {"/", KeyKind::Op},       {"⌫", KeyKind::Danger}},
            {{"4", KeyKind::Digit},  {"5", KeyKind::Digit},  {"6", KeyKind::Digit},  {"*", KeyKind::Op},       {"^", KeyKind::Op}},
            {{"1", KeyKind::Digit},  {"2", KeyKind::Digit},  {"3", KeyKind::Digit},  {"-", KeyKind::Op},       {"+", KeyKind::Op}},
        };
        for (int r = 0; r < 5; ++r) {
            for (int c = 0; c < 5; ++c) {
                grid->addWidget(makeKey(rows[r][c].label, rows[r][c].kind), r, c);
            }
        }
        left->addLayout(grid);

        auto* bot = new QHBoxLayout();
        bot->setSpacing(8);
        bot->addWidget(makeKey("0", KeyKind::Digit), 2);
        bot->addWidget(makeKey(".", KeyKind::Digit), 1);
        bot->addWidget(makeKey("%", KeyKind::Op), 1);
        auto* eq = new KeycapButton("=", KeyKind::Equals);
        connect(eq, &QPushButton::clicked, this, [this]() { evaluate(); });
        bot->addWidget(eq, 2);
        left->addLayout(bot);

        auto* leftHost = new QWidget();
        leftHost->setFixedWidth(356);
        leftHost->setLayout(left);
        root->addWidget(leftHost);

        // Structured History Tape (width 220 px -> 356/220 = 1.618 phi!)
        auto* tapeCard = new design::GlassCard(16);
        tapeCard->setFixedWidth(220);
        auto* tLay = new QVBoxLayout(tapeCard);
        tLay->setContentsMargins(14, 14, 14, 12);
        tLay->setSpacing(8);
        auto* tHead = new QHBoxLayout();
        auto* tl = new QLabel("HISTORY");
        tl->setObjectName("Overline");
        tHead->addWidget(tl);
        tHead->addStretch(1);
        auto* clr = new QPushButton("Clear");
        clr->setObjectName("Ghost");
        clr->setStyleSheet("color: #8b95b8; font-size: 11px; padding: 2px 6px;");
        connect(clr, &QPushButton::clicked, this, [this]() { clearHistory(); });
        tHead->addWidget(clr);
        tLay->addLayout(tHead);

        auto* tScroll = new QScrollArea();
        tScroll->setWidgetResizable(true);
        tScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* tHost = new QWidget();
        tHost->setStyleSheet("background: transparent;");
        m_histLay = new QVBoxLayout(tHost);
        m_histLay->setContentsMargins(0, 0, 0, 0);
        m_histLay->setSpacing(6);
        m_histLay->setAlignment(Qt::AlignTop);
        tScroll->setWidget(tHost);
        tLay->addWidget(tScroll, 1);

        m_emptyHist = new QLabel("Calculations appear here.\nClick any entry to reuse.");
        m_emptyHist->setWordWrap(true);
        m_emptyHist->setObjectName("Muted");
        m_emptyHist->setAlignment(Qt::AlignCenter);
        m_histLay->addWidget(m_emptyHist);

        root->addWidget(tapeCard);
    }

private:
    QPushButton* makeKey(const QString& label, KeyKind kind) {
        auto* b = new KeycapButton(label, kind);
        connect(b, &QPushButton::clicked, this, [this, label]() {
            if (label == "AC") { m_input->clear(); m_preview->clear(); }
            else if (label == "⌫") m_input->backspace();
            else m_input->insert(label);
            m_input->setFocus();
        });
        return b;
    }

    void clearHistory() {
        while (QLayoutItem* item = m_histLay->takeAt(0)) {
            if (QWidget* w = item->widget()) { if (w != m_emptyHist) w->deleteLater(); }
            delete item;
        }
        m_histLay->addWidget(m_emptyHist);
        m_emptyHist->show();
    }

    void evaluate() {
        const QString expr = m_input->text().trimmed();
        if (expr.isEmpty()) return;
        QString res;
        QString errMsg;
        bool handled = false;
        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-calc-eval");
        if (QFileInfo::exists(bloodBin)) {
            QProcess proc;
            proc.start(bloodBin, {"--json", expr});
            if (proc.waitForFinished(2000)) {
                const QJsonObject obj = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
                if (obj.contains("ok")) {
                    handled = true;
                    if (obj["ok"].toBool()) res = QString::number(obj["value"].toDouble(), 'g', 12);
                    else errMsg = obj["error"].toString("Error");
                }
            }
        }
        if (!handled) {
            try {
                ExprParser parser(expr);
                res = QString::number(parser.parse(), 'g', 12);
            } catch (const std::exception& ex) {
                errMsg = QString::fromLatin1(ex.what());
            }
        }
        if (!errMsg.isEmpty()) {
            m_preview->setText(errMsg);
            return;
        }
        {
            m_preview->setText(expr + " =");
            m_emptyHist->hide();
            auto* entry = new QPushButton();
            entry->setFixedHeight(54);
            entry->setCursor(Qt::PointingHandCursor);
            entry->setStyleSheet(
                "QPushButton { background: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,16); border-radius: 10px; padding: 0; }"
                "QPushButton:hover { background: rgba(125,207,255,30); border-color: rgba(125,207,255,95); }");
            auto* eLay = new QVBoxLayout(entry);
            eLay->setContentsMargins(10, 6, 10, 6);
            eLay->setSpacing(2);
            auto* el = new QLabel(expr + " =");
            el->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            el->setAlignment(Qt::AlignRight);
            el->setStyleSheet("color: #8b95b8; font-size: 11px; background: transparent;");
            auto* rl = new QLabel(res);
            rl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            rl->setAlignment(Qt::AlignRight);
            rl->setStyleSheet("color: #e8ecf8; font-size: 15px; font-weight: 700; background: transparent;");
            eLay->addWidget(el);
            eLay->addWidget(rl);
            connect(entry, &QPushButton::clicked, this, [this, expr]() { m_input->setText(expr); m_input->setFocus(); });
            m_histLay->insertWidget(0, entry);
            m_input->setText(res);
        }
    }

    QLabel* m_preview = nullptr;
    QLineEdit* m_input = nullptr;
    QVBoxLayout* m_histLay = nullptr;
    QLabel* m_emptyHist = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Calculator");
    CalcWindow win;
    win.show();
    return app.exec();
}
