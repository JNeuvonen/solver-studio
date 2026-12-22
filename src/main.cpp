#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <iostream>

#include "models/studio_controller.hpp"
#include "scenegraph/nlhe_matrix_item.hpp"
#include "scenegraph/range_picker_item.hpp"

int main(int argc, char* argv[]) {
  QGuiApplication app(argc, argv);
  app.setApplicationName("Solver Studio");
  app.setOrganizationName("SolverStudio");

  QCommandLineParser parser;
  parser.setApplicationDescription("Solver Studio — GPU NLHE / PLO4 Poker Research Workstation");
  parser.addHelpOption();
  QCommandLineOption preflopOpt(
      QStringList{QStringLiteral("p"), QStringLiteral("preflop")},
      QStringLiteral("Open directly into the Preflop Library Hub (optionally pass <path> to open a specific sim)."));
  QCommandLineOption trainOpt(
      QStringList{QStringLiteral("t"), QStringLiteral("train")},
      QStringLiteral("Launch directly into the HU NLHE GTO Trainer (3BP default)."));
  QCommandLineOption potOpt(
      QStringList{QStringLiteral("pot")},
      QStringLiteral("Initial trainer pot type: 3bp, srp, 4bp, or 3bp200."),
      QStringLiteral("pot"));
  QCommandLineOption realOpt(
      QStringList{QStringLiteral("real")},
      QStringLiteral("Launch trainer directly into Real Poker 100bb mode."));
  QCommandLineOption plo4ExOpt(
      QStringList{QStringLiteral("plo4-explorer")},
      QStringLiteral("Launch directly into the PLO4 Tree & Range Explorer."));
  QCommandLineOption presolveOpt(
      QStringList{QStringLiteral("presolve-pack")},
      QStringLiteral("Headless batch pre-solve trainer flop pack: 3bp, srp, 4bp, 3bp200, or all."),
      QStringLiteral("pot"));
  QCommandLineOption presolveLimitOpt(
      QStringList{QStringLiteral("presolve-limit")},
      QStringLiteral("Max flops per pot to pre-solve (default 50)."),
      QStringLiteral("n"), QStringLiteral("50"));
  parser.addOption(preflopOpt);
  parser.addOption(trainOpt);
  parser.addOption(potOpt);
  parser.addOption(realOpt);
  parser.addOption(plo4ExOpt);
  parser.addOption(presolveOpt);
  parser.addOption(presolveLimitOpt);
  parser.addPositionalArgument(
      QStringLiteral("path"),
      QStringLiteral("Optional preflop sim directory, all_ranges.json, or preflop_state.bin to open directly."));
  parser.process(app);

  if (parser.isSet(presolveOpt)) {
    const QString which = parser.value(presolveOpt).toLower();
    const int lim = std::max(1, parser.value(presolveLimitOpt).toInt());
    studio::TrainerModel tm;
    if (which == "3bp" || which == "all") tm.presolvePackSync(0, lim);
    if (which == "srp" || which == "all") tm.presolvePackSync(1, lim);
    if (which == "4bp" || which == "all") tm.presolvePackSync(2, lim);
    if (which == "3bp200" || which == "all") tm.presolvePackSync(4, lim);
    return 0;
  }

  QString cli_preflop_path;
  if (!parser.positionalArguments().isEmpty()) {
    cli_preflop_path = parser.positionalArguments().first();
  }

  QQuickStyle::setStyle("Basic");

  QFont defaultFont("Inter");
  defaultFont.setPixelSize(13);
  app.setFont(defaultFont);

  qmlRegisterType<studio::NlheMatrixItem>("SolverStudio", 1, 0, "NlheMatrixItem");
  qmlRegisterType<studio::RangePickerItem>("SolverStudio", 1, 0, "RangePickerItem");

  studio::StudioController controller;

  const QByteArray preset = qgetenv("SOLVER_STUDIO_PRESET");
  if (!preset.isEmpty()) {
    controller.loadPreset(QString::fromUtf8(preset), false);
  }

  if (parser.isSet(trainOpt) || parser.isSet(realOpt)) {
    int pt = -1;
    if (parser.isSet(potOpt)) {
      const QString p = parser.value(potOpt).toLower();
      if (p == "3bp") pt = 0;
      else if (p == "srp") pt = 1;
      else if (p == "4bp") pt = 2;
      else if (p == "3bp200") pt = 4;
      else if (p == "srp200") pt = 9;
      else if (p == "4bp200") pt = 10;
      else if (p == "real200") pt = 9;
      else if (p == "plo4" || p == "plo4_3bp") pt = 5;
      else if (p == "plo4_srp") pt = 6;
      else if (p == "plo4_4bp") pt = 7;
      else if (p == "plo4_real") { pt = 5; }
      else if (p == "plo4_preflop") { pt = 5; }
    }
    int mode = parser.isSet(realOpt) ? 1 : -1;
    if (parser.isSet(potOpt) && parser.value(potOpt).toLower() == "real200") mode = 4;
    if (parser.isSet(potOpt) && parser.value(potOpt).toLower() == "plo4_real") mode = 2;
    if (parser.isSet(potOpt) && parser.value(potOpt).toLower() == "plo4_preflop") mode = 3;
    controller.openTrainer(pt, mode);
  } else if (!cli_preflop_path.isEmpty()) {
    const QFileInfo fi(cli_preflop_path);
    const QString resolved = fi.exists() ? fi.absoluteFilePath() : cli_preflop_path;
    controller.openPreflopPath(resolved);
  } else if (parser.isSet(plo4ExOpt)) {
    controller.setNavSection(4);
  } else if (parser.isSet(preflopOpt)) {
    controller.setNavSection(1);
  }

  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty("studio", &controller);

  const QUrl url(QStringLiteral("qrc:/SolverStudio/qml/Main.qml"));
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreated, &app,
      [url](QObject* obj, const QUrl& objUrl) {
        if (!obj && url == objUrl) QCoreApplication::exit(-1);
      },
      Qt::QueuedConnection);
  engine.load(url);

  // Apply explicit QA window resolution if requested (e.g. 1920x1080 or 2560x1440).
  const int req_w = qgetenv("SOLVER_STUDIO_WIDTH").toInt();
  const int req_h = qgetenv("SOLVER_STUDIO_HEIGHT").toInt();
  if (req_w > 0 && req_h > 0 && !engine.rootObjects().isEmpty()) {
    if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
      win->resize(req_w, req_h);
    }
  }

  const QByteArray nav_env = qgetenv("SOLVER_STUDIO_NAV");
  if (!nav_env.isEmpty()) {
    controller.setNavSection(nav_env.toInt());
  }

  if (!qgetenv("SOLVER_STUDIO_OPEN_RANGE_DLG").isEmpty()) {
    QTimer::singleShot(150, &app, [&]() { controller.openRangeEditor("OOP"); });
  }

  const QByteArray shot_path = qgetenv("SOLVER_STUDIO_SCREENSHOT");
  const bool auto_solve = !qgetenv("SOLVER_STUDIO_AUTOSOLVE").isEmpty();

  if (!shot_path.isEmpty() && auto_solve) {
    QObject::connect(&controller, &studio::StudioController::solveStateChanged, &app, [&]() {
      if (!controller.solving() && controller.hasSolution()) {
        controller.setActiveMode(1);  // Switch to Solution Explorer
        QTimer::singleShot(450, &app, [&]() {
          if (!engine.rootObjects().isEmpty()) {
            if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
              win->grabWindow().save(QString::fromUtf8(shot_path));
              std::cout << "QA_SOLVED: game=" << (controller.isPlo4() ? "PLO4" : "NLHE")
                        << " dEV=" << controller.exploitabilityPct()
                        << "% ms=" << controller.elapsedMs()
                        << " combos=" << controller.activeCombos()
                        << " out=" << shot_path.constData() << "\n";
            }
          }
          app.quit();
        });
      }
    });
    QMetaObject::invokeMethod(&controller, "startSolve", Qt::QueuedConnection);
  } else if (!shot_path.isEmpty()) {
    QTimer::singleShot(450, &app, [&]() {
      if (!engine.rootObjects().isEmpty()) {
        if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
          win->grabWindow().save(QString::fromUtf8(shot_path));
          std::cout << "QA_CAPTURED: " << shot_path.constData() << "\n";
        }
      }
      app.quit();
    });
  }

  return app.exec();
}
