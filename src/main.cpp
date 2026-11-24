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

  if (!qgetenv("SOLVER_STUDIO_OPEN_RANGE_DLG").isEmpty()) {
    QTimer::singleShot(150, &app, [&]() { controller.openRangeEditor("OOP"); });
  }

  const QByteArray shot_path = qgetenv("SOLVER_STUDIO_SCREENSHOT");
  if (!shot_path.isEmpty()) {
    QTimer::singleShot(450, &app, [&]() {
      if (!engine.rootObjects().isEmpty()) {
        if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
          win->grabWindow().save(QString::fromUtf8(shot_path));
          std::cout << "CAPTURED: " << shot_path.constData() << "\n";
        }
      }
      app.quit();
    });
  }

  return app.exec();
}
