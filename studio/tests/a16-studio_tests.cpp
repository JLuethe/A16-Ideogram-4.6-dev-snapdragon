#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8() +
                       "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class A16PhotoStudioTests : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void masksHistoryAndExport() {
        QTemporaryDir dir;
        QImage source(60, 40, QImage::Format_RGB32);
        source.fill(Qt::white);
        for (int x = 10; x < 25; ++x)
            for (int y = 5; y < 25; ++y)
                source.setPixelColor(x, y, QColor("#d96a27"));
        source.setPixelColor(48, 20, QColor("#d96a27"));
        const QString path = dir.filePath("photo.png");
        QVERIFY(source.save(path));
        Backend editor;
        editor.openPhoto(path);
        QTRY_VERIFY(!editor.busy());
        editor.selectAt(.25, .3, 40);
        QTRY_VERIFY(!editor.busy());
        QVERIFY(editor.selected());
        auto mask = editor.image("mask");
        QCOMPARE(mask.pixelColor(15, 12).alpha(), 255);
        QCOMPARE(mask.pixelColor(48, 20).alpha(), 0);
        editor.beginStroke(.8, .5, 3, false);
        editor.endStroke();
        QVERIFY(editor.image("mask").pixelColor(48, 20).alpha() > 0);
        editor.beginStroke(.8, .5, 5, true);
        editor.endStroke();
        QCOMPARE(editor.image("mask").pixelColor(48, 20).alpha(), 0);
        editor.undo();
        QVERIFY(editor.image("mask").pixelColor(48, 20).alpha() > 0);
        editor.redo();
        QCOMPARE(editor.image("mask").pixelColor(48, 20).alpha(), 0);
        editor.selectAt(.25, .3, 40, true);
        QTRY_VERIFY(!editor.busy());
        QCOMPARE(editor.image("mask").pixelColor(15, 12).alpha(), 0);
        editor.undo();
        QCOMPARE(editor.image("mask").pixelColor(15, 12).alpha(), 255);
        editor.setSoftness(3);
        const auto softened = editor.image("mask");
        QCOMPARE(softened.pixelColor(9, 12).alpha(), 0);
        QVERIFY(softened.pixelColor(10, 12).alpha() > 0 && softened.pixelColor(10, 12).alpha() < 255);
        QCOMPARE(softened.pixelColor(17, 14).alpha(), 255);
        editor.setSoftness(6);
        editor.setSoftness(3);
        QCOMPARE(editor.image("mask"), softened);
        editor.previewColor(QColor("#5577aa"));
        editor.previewColor(QColor("#228b22"));
        QTRY_VERIFY(editor.previewAvailable() &&
                    editor.image("preview").pixelColor(15, 12) == QColor("#228b22"));
        QCOMPARE(editor.image("preview").pixelColor(48, 20), source.pixelColor(48, 20));
        editor.save(dir.filePath("mask.png"), true);
        QTRY_VERIFY(!editor.busy());
        editor.clearMask();
        QVERIFY(!editor.selected());
        editor.openMask(dir.filePath("mask.png"));
        QTRY_VERIFY(!editor.busy());
        QVERIFY(editor.selected());
        editor.apply("#228b22", false);
        QTRY_VERIFY_WITH_TIMEOUT(!editor.busy(), 15000);
        QVERIFY2(editor.hasResult(), qPrintable(editor.status()));
        auto result = editor.image("result");
        QCOMPARE(result.size(), source.size());
        QCOMPARE(result.pixelColor(48, 20), source.pixelColor(48, 20));
        QCOMPARE(result.pixelColor(15, 12), QColor("#228b22"));
        editor.apply("Change the color.", true);
        QVERIFY(editor.cancellable());
        editor.cancelJob();
        QTRY_VERIFY(!editor.busy());
        QCOMPARE(editor.status(), QString("Edit cancelled"));
        QCOMPARE(editor.image("result"), result);
        editor.save(path, false);
        QCOMPARE(QImage(path).pixelColor(15, 12), source.pixelColor(15, 12));
        editor.save(dir.filePath("out.png"), false);
        QTRY_VERIFY(!editor.busy());
        QCOMPARE(QImage(dir.filePath("out.png")).pixelColor(15, 12), QColor("#228b22"));
        QVERIFY(!editor.dirty());
    }

    void localModelSession() {
        if (!qEnvironmentVariableIsSet("A16_TEST_MODEL"))
            QSKIP("Set A16_TEST_MODEL to run with local weights.");
        Backend editor;
        editor.openPhoto(":/astronaut.png");
        QTRY_VERIFY(!editor.busy());
        editor.selectAt(.17, .64, 45);
        QTRY_VERIFY(!editor.busy());
        QVERIFY(editor.selected());
        const auto outside = editor.image("photo").pixelColor(225, 90);
        QTemporaryDir temp;
        QImage last;
        for (const QString &color : {QString("deep blue"), QString("bright green")}) {
            if (!last.isNull()) {
                editor.apply("Make the suit yellow.", true, 384);
                QTRY_VERIFY_WITH_TIMEOUT(editor.stepsTotal() > 0 || !editor.busy(), 90000);
                QVERIFY2(editor.stepsTotal() > 0, qPrintable(editor.status()));
                QElapsedTimer cancelTime;
                cancelTime.start();
                qInfo() << "Cancelling at" << editor.status();
                editor.cancelJob();
                QTRY_VERIFY_WITH_TIMEOUT(!editor.busy(), 90000);
                QCOMPARE(editor.status(), QString("Edit cancelled"));
                QCOMPARE(editor.image("result"), last);
                qInfo() << "Server acknowledged cancellation in" << cancelTime.elapsed() << "ms";
            }
            QElapsedTimer elapsed;
            elapsed.start();
            editor.apply(QString("Change the astronaut's orange suit to %1. Keep everything else the same.")
                             .arg(color),
                         true);
            QTRY_VERIFY_WITH_TIMEOUT(!editor.busy(), 120000);
            QVERIFY2(editor.status() == QString("Edit ready"), qPrintable(editor.status()));
            auto im = editor.image("result");
            QCOMPARE(im.size(), QSize(512, 512));
            QCOMPARE(im.pixelColor(225, 90), outside);
            QVERIFY(im != last);
            last = im;
            qInfo() << "Model edit" << color << elapsed.elapsed() << "ms";
            const QString dest = qEnvironmentVariable("A16_TEST_ARTIFACTS", temp.path());
            QVERIFY(im.save(QDir(dest).filePath(color + ".png")));
        }
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(
            dir.path() + "/ru.json",
            R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"} ||
                                    value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf(
                                [&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.addImageProvider("studio", new StudioImages(&backend));
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        backend.openPhoto(":/astronaut.png");
        QTRY_VERIFY(!backend.busy());
        auto *canvas = item(window->contentItem(), "paint");
        QVERIFY(canvas);
        QTRY_VERIFY(canvas->width() > 100);
        auto spot = canvas->mapToScene(QPointF(canvas->width() * .18, canvas->height() * .63)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, spot);
        QTRY_VERIFY(backend.selected());
        auto otherPanel = canvas->mapToScene(QPointF(canvas->width() * .62, canvas->height() * .58)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, otherPanel);
        QTRY_VERIFY(!backend.busy());
        QTest::keyClick(window, Qt::Key_B);
        QTRY_COMPARE(window->property("tool").toString(), QString("brush"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, spot + QPoint(0, -40));
        QTest::keyClick(window, Qt::Key_E);
        QTRY_COMPARE(window->property("tool").toString(), QString("erase"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, spot);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(backend.canRedo());
        auto *apply = item(window->contentItem(), "apply");
        QVERIFY(apply && apply->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          apply->mapToScene(apply->boundingRect().center()).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(backend.hasResult(), 10000);
        QCOMPARE(window->property("view").toString(), QString("result"));
        const QString outputDirectory = qEnvironmentVariable("A16_TEST_ARTIFACTS");
        if (!outputDirectory.isEmpty()) {
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(outputDirectory).filePath("editor-result.png")));
        }
        auto *selectTab = item(window->contentItem(), "selectionTab");
        auto *originalTab = item(window->contentItem(), "originalTab");
        QVERIFY(originalTab && selectTab);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          originalTab->mapToScene(originalTab->boundingRect().center()).toPoint());
        QCOMPARE(window->property("view").toString(), QString("original"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          selectTab->mapToScene(selectTab->boundingRect().center()).toPoint());
        QCOMPARE(window->property("view").toString(), QString("mask"));
        auto click = [&](QQuickItem *i) {
            QVERIFY(i);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              i->mapToScene(i->boundingRect().center()).toPoint());
        };
        click(item(window->contentItem(), "zoomIn"));
        QVERIFY(window->property("zoom").toDouble() > 1);
        auto *surface = item(window->contentItem(), "panSurface");
        QVERIFY(surface);
        auto center = surface->mapToScene(surface->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::MiddleButton, Qt::NoModifier, center);
        QTest::mouseMove(window, center + QPoint(0, 35));
        QTest::mouseRelease(window, Qt::MiddleButton, Qt::NoModifier, center + QPoint(0, 35));
        QVERIFY(window->property("offsetY").toDouble() > 0);
        QTest::keyClick(window, Qt::Key_B);
        const auto detail = canvas->mapToScene(QPointF(canvas->width() * .55, canvas->height() * .41));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, detail.toPoint());
        const auto zoomedMask = backend.image("mask");
        QVERIFY(zoomedMask.pixelColor(int(.55 * zoomedMask.width()), int(.41 * zoomedMask.height())).alpha() > 0);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_0);
        QCOMPARE(window->property("zoom").toDouble(), 1.);
        click(item(window->contentItem(), "liveTab"));
        QTRY_VERIFY(backend.previewAvailable());
        auto previous = backend.previewVersion();
        window->setProperty("swatch", QColor("#2853a6"));
        QTRY_VERIFY(backend.previewVersion() > previous);
        click(item(window->contentItem(), "compare"));
        QTRY_VERIFY(window->property("comparing").toBool());
        auto *divider = item(window->contentItem(), "comparisonDivider");
        QVERIFY(divider && divider->isVisible());
        auto handle = divider->mapToScene(divider->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, handle);
        QTest::mouseMove(window, handle - QPoint(90, 0));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, handle - QPoint(90, 0));
        QVERIFY(window->property("split").toDouble() < .45);
        if (!outputDirectory.isEmpty()) {
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(outputDirectory).filePath("studio-compare.png")));
        }
        click(selectTab);
        auto *modelTab = item(window->contentItem(), "modelTab");
        QVERIFY(modelTab);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          modelTab->mapToScene(modelTab->boundingRect().center()).toPoint());
        auto *prompt = item(window->contentItem(), "prompt");
        QVERIFY(prompt && prompt->isVisible());
        const auto toolBeforeTyping = window->property("tool").toString();
        prompt->forceActiveFocus();
        for (auto k : {Qt::Key_B, Qt::Key_L, Qt::Key_U, Qt::Key_E})
            QTest::keyClick(window, k);
        QTRY_COMPARE(prompt->property("text").toString(), QString("blue"));
        QCOMPARE(window->property("tool").toString(), toolBeforeTyping);
        const QString artifactDir = qEnvironmentVariable("A16_TEST_ARTIFACTS");
        if (!artifactDir.isEmpty()) {
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(artifactDir).filePath("studio.png")));
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(A16PhotoStudioTests)
#include "a16-studio_tests.moc"
