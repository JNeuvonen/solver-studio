#include <QSignalSpy>
#include <QtTest/QtTest>
#include <cmath>

#include "analytics/hand_history.hpp"
#include "models/range_editor.hpp"
#include "models/studio_controller.hpp"

class TestSolverStudio : public QObject {
  Q_OBJECT

 private slots:
  void testRangeEditorMixedWeights() {
    studio::RangeEditor ed;
    ed.openFor("OOP", "AA, KK, AQo:0.75, A5s:0.5");
    // AA=6, KK=6, AQo=12*0.75=9, A5s=4*0.5=2 => 23.0 combos
    QVERIFY(std::abs(ed.totalCombos() - 23.0) < 0.05);
    ed.setCellWeight(0, 1, 1.0);  // AKs (+4 combos)
    QVERIFY(std::abs(ed.totalCombos() - 27.0) < 0.05);
    ed.clearAll();
    QCOMPARE(ed.totalCombos(), 0.0);
  }

  void testHandHistoryParserFixtures() {
    auto hands = studio::load_hand_history_file("/home/jneuv/code/solver-studio/fixtures/sample_hands.txt");
    QCOMPARE(static_cast<int>(hands.size()), 4);
    QVERIFY(hands[0].is_plo4);
    QCOMPARE(hands[0].pot_type, QString("SRP"));
    QCOMPARE(hands[0].flop_cards.size(), 3);
    QCOMPARE(hands[0].turn_card, QString("4h"));
    QCOMPARE(hands[0].river_card, QString("2s"));
    QVERIFY(hands[0].hero_net_bb > 0.0);

    QVERIFY(!hands[2].is_plo4);  // NLHE hand
    QCOMPARE(hands[2].pot_type, QString("3BP"));
  }

  void testDuplicateBoardCardPreventionAndInvalidRangeSafety() {
    studio::StudioController ctrl;
    ctrl.createNewTree(true, 0, "srp");
    ctrl.clearBoard();
    ctrl.toggleBoardCard("As");
    ctrl.toggleBoardCard("Kd");
    ctrl.toggleBoardCard("7c");
    QCOMPARE(ctrl.boardCards().size(), 3);
    // Toggling a 4th card on Flop is ignored (limit 3)
    ctrl.toggleBoardCard("2s");
    QCOMPARE(ctrl.boardCards().size(), 3);
    // Toggling an existing card removes it instead of duplicating
    ctrl.toggleBoardCard("As");
    QCOMPARE(ctrl.boardCards().size(), 2);

    // Invalid PLO4 range must NOT throw or crash; must set errorText cleanly
    ctrl.setOopRangeStr("AA-77, INVALID$$$");
    ctrl.estimateTree();
    QVERIFY(!ctrl.errorText().isEmpty());
  }

  void testRealNlheRiverSolveAndNodeLock() {
    studio::StudioController ctrl;
    ctrl.createNewTree(false, 2, "3bp");
    ctrl.setRakePct(0.0);
    QSignalSpy spy(&ctrl, &studio::StudioController::solveStateChanged);
    ctrl.startSolve();

    // Wait up to 5 seconds for convergence
    QVERIFY(QTest::qWaitFor([&]() { return !ctrl.solving() && ctrl.hasSolution(); }, 5000));
    QVERIFY(ctrl.activeCombos() > 0);
    QVERIFY(ctrl.exploitabilityPct() >= 0.0);
    QVERIFY(ctrl.exploitabilityPct() < 0.25);
    QVERIFY(ctrl.hasExactComboEvs());
    QVERIFY(ctrl.canNodeLock());
    QVERIFY(ctrl.currentActions().size() >= 2);
  }

  void testHistoricalHandToSolverBridge() {
    studio::StudioController ctrl;
    ctrl.openHistoricalHandInSolver(0, 2);
    QVERIFY(ctrl.isPlo4());
    QCOMPARE(ctrl.startStreet(), 2);
    QCOMPARE(ctrl.boardCards().size(), 5);
    QCOMPARE(ctrl.navSection(), 0);
  }
};

QTEST_MAIN(TestSolverStudio)
#include "test_studio.moc"
