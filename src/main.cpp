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
