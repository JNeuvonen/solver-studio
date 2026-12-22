#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <array>
#include <cstdint>
#include <vector>

#include "solver_engine/preflop_solver.hpp"

namespace studio {

class PreflopHandListModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles {
    HandTextRole = Qt::UserRole + 1,
    SuitTagRole,
    CategoryRole,
    CombosRole,
    ReachPctRole,
    ActionProbsRole,
    ActionLabelsRole,
    ActionColorsRole,
    CardsRole,
  };

  struct Row {
    uint16_t canon_id = 0;
    QString hand_text;
    QString suit_tag;
    QString category;
    QStringList cards;
    int mult = 0;
    double reach_combos = 0.0;
    double reach_pct = 0.0;
    std::vector<double> probs;
  };

  explicit PreflopHandListModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  void setRows(std::vector<Row> rows, QStringList action_labels, QStringList action_colors);

 private:
  std::vector<Row> rows_;
  QStringList action_labels_;
  QStringList action_colors_;
};

class PreflopAnalyzerModel : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool loaded READ loaded NOTIFY dataChanged)
  Q_PROPERTY(bool isNlhe READ isNlhe NOTIFY dataChanged)
  Q_PROPERTY(bool isMultiway READ isMultiway NOTIFY dataChanged)
  Q_PROPERTY(bool hasCurrentStrategy READ hasCurrentStrategy NOTIFY dataChanged)
  Q_PROPERTY(QString filePath READ filePath NOTIFY dataChanged)
  Q_PROPERTY(QString statusText READ statusText NOTIFY dataChanged)
  Q_PROPERTY(int iteration READ iteration NOTIFY dataChanged)
  Q_PROPERTY(int selectedNodeIndex READ selectedNodeIndex WRITE setSelectedNodeIndex NOTIFY viewChanged)
  Q_PROPERTY(bool showCurrentStrategy READ showCurrentStrategy WRITE setShowCurrentStrategy NOTIFY viewChanged)
  Q_PROPERTY(int selectedCategory READ selectedCategory WRITE setSelectedCategory NOTIFY viewChanged)
  Q_PROPERTY(int selectedSuitFilter READ selectedSuitFilter WRITE setSelectedSuitFilter NOTIFY viewChanged)
  Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY viewChanged)
  Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY viewChanged)
  Q_PROPERTY(QVariantList decisionNodes READ decisionNodes NOTIFY viewChanged)
  Q_PROPERTY(QVariantList mttSeats READ mttSeats NOTIFY viewChanged)
  Q_PROPERTY(QString selectedMttSeat READ selectedMttSeat WRITE setSelectedMttSeat NOTIFY viewChanged)
  Q_PROPERTY(QVariantList seatNodes READ seatNodes NOTIFY viewChanged)
  Q_PROPERTY(QVariantList treeBreadcrumbs READ treeBreadcrumbs NOTIFY viewChanged)
  Q_PROPERTY(bool canStepBack READ canStepBack NOTIFY viewChanged)
  Q_PROPERTY(QVariantList currentActions READ currentActions NOTIFY viewChanged)
  Q_PROPERTY(QVariantList categoryRows READ categoryRows NOTIFY viewChanged)
  Q_PROPERTY(QVariantList nlheMatrixCells READ nlheMatrixCells NOTIFY viewChanged)
  Q_PROPERTY(QString activeNodeTitle READ activeNodeTitle NOTIFY viewChanged)
  Q_PROPERTY(QString activePlayer READ activePlayer NOTIFY viewChanged)
  Q_PROPERTY(double activeReachPct READ activeReachPct NOTIFY viewChanged)
  Q_PROPERTY(int filteredHandCount READ filteredHandCount NOTIFY viewChanged)
  Q_PROPERTY(double filteredCombos READ filteredCombos NOTIFY viewChanged)
  Q_PROPERTY(double filteredPct READ filteredPct NOTIFY viewChanged)
  Q_PROPERTY(QVariantList filteredActions READ filteredActions NOTIFY viewChanged)
  Q_PROPERTY(QObject* handListModel READ handListModel CONSTANT)
  Q_PROPERTY(QStringList libraryFormats READ libraryFormats NOTIFY libraryChanged)
  Q_PROPERTY(QString selectedFormat READ selectedFormat WRITE setSelectedFormat NOTIFY libraryChanged)
  Q_PROPERTY(QVariantList librarySims READ librarySims NOTIFY libraryChanged)
  Q_PROPERTY(QString activeSimDir READ activeSimDir NOTIFY dataChanged)

 public:
  explicit PreflopAnalyzerModel(QObject* parent = nullptr);

  bool loaded() const { return loaded_; }
  bool isNlhe() const { return is_nlhe_; }
  bool isMultiway() const { return is_multiway_; }
  bool hasCurrentStrategy() const { return !is_nlhe_ || nlhe_has_current_; }
  QString filePath() const { return file_path_; }
  QString statusText() const { return status_text_; }
  int iteration() const { return iter_; }
  int selectedNodeIndex() const { return selected_node_; }
  bool showCurrentStrategy() const { return show_current_; }
  int selectedCategory() const { return selected_cat_; }
  int selectedSuitFilter() const { return selected_suit_; }
  QString searchQuery() const { return search_query_; }
  int sortMode() const { return sort_mode_; }
  QVariantList decisionNodes() const { return decision_nodes_; }
  QVariantList mttSeats() const { return mtt_seats_; }
  QString selectedMttSeat() const { return selected_mtt_seat_; }
  QVariantList seatNodes() const { return seat_nodes_; }
  QVariantList treeBreadcrumbs() const { return tree_breadcrumbs_; }
  bool canStepBack() const { return !tree_path_.empty(); }
  QVariantList currentActions() const { return current_actions_; }
  QVariantList categoryRows() const { return category_rows_; }
  QVariantList nlheMatrixCells() const { return nlhe_matrix_cells_; }
  QString activeNodeTitle() const { return active_node_title_; }
  QString activePlayer() const { return active_player_; }
  double activeReachPct() const { return active_reach_pct_; }
  int filteredHandCount() const { return filtered_hand_count_; }
  double filteredCombos() const { return filtered_combos_; }
  double filteredPct() const { return filtered_pct_; }
  QVariantList filteredActions() const { return filtered_actions_; }
  QObject* handListModel() { return &hand_list_; }
  QStringList libraryFormats() const { return library_formats_; }
  QString selectedFormat() const { return selected_format_; }
  QVariantList librarySims() const;
  QString activeSimDir() const { return active_sim_dir_; }

  void setSelectedFormat(const QString& fmt);
  void setSelectedMttSeat(const QString& seat);
  void setSelectedNodeIndex(int idx);
  void setShowCurrentStrategy(bool v);
  void setSelectedCategory(int cat);
  void setSelectedSuitFilter(int sf);
  void setSearchQuery(const QString& q);
  void setSortMode(int m);

  Q_INVOKABLE bool loadCheckpoint(const QString& path);
  Q_INVOKABLE void selectSim(const QString& path);
  Q_INVOKABLE void rescanLibrary();
  Q_INVOKABLE void resetFilters();
  Q_INVOKABLE void takeTreeAction(int actionIdx);
  Q_INVOKABLE void jumpToBreadcrumb(int crumbIdx);
  Q_INVOKABLE void stepBack();
  Q_INVOKABLE void resetToRoot();
  Q_INVOKABLE void jumpToSeatRfi(const QString& seat);

 signals:
  void dataChanged();
  void viewChanged();
  void libraryChanged();

 private:
  struct CanonMeta {
    QString hand_text;
    QString rank_key;   // e.g. "AAKK" for fast substring search
    QString suit_tag;   // "ds", "ss", "3s", "r"
    QStringList cards;  // {"As", "Ah", "Ks", "Kh"}
    std::array<solver::Card, 4> raw_cards{};
    int suit_bucket = 0;  // 1=ds, 2=ss, 3=3s/mono, 4=r
    int cat_bucket = 0;   // 1..10
    int mult = 0;
    int rank_score = 0;
  };

  struct NlheActionData {
    QString kind;
    QString label;
    QString color;
    int child_index = -1;  // -1 = terminal (Flop / AllIn / FoldWin)
    std::array<double, 169> probs{};
    std::array<double, 169> cur_probs{};
  };

  struct NlheNodeData {
    QString title;
    QString raw_key;     // e.g. "UTG_Open", "UTGR_BTNC_BB"
    QString clean_label;
    QString spot_badge;  // "RFI", "2-Way", "3-Way", "vs Limp"
    QString player;
    QString subtitle;
    std::array<double, 169> reach{};
    std::array<double, 169> cur_reach{};
    std::vector<NlheActionData> actions;
  };

  struct TreeStep {
    int node_idx = 0;
    int action_idx = -1;
  };

  void inferNlheTreeLinks();
  void rebuildBreadcrumbs();

  void ensureIsoBuilt();
  bool loadNlheJson(const QString& json_path);
  bool loadMonkerPlo4Dir(const QString& dir_path);
  void rebuildView();
  void rebuildNlheView();
  static QString actionColor(solver::PreflopAction::Kind kind);
  static QString actionColorFromKind(const QString& kind);

  bool iso_built_ = false;
  solver::Plo4PreflopIsoMap iso_;
  std::vector<CanonMeta> meta_;

  bool loaded_ = false;
  bool is_nlhe_ = false;
  bool is_multiway_ = false;
  bool nlhe_has_current_ = false;
  QString file_path_;
  QString status_text_;
  int iter_ = 0;
  solver::PreflopGameTree tree_;
  std::vector<float> regrets_;
  std::vector<float> avg_strat_;
  std::vector<float> cur_strat_;
  std::vector<std::vector<float>> node_reach_0_;
  std::vector<std::vector<float>> node_reach_1_;
  std::vector<NlheNodeData> nlhe_nodes_;

  int selected_node_ = 0;
  bool show_current_ = false;
  int selected_cat_ = 0;    // 0 = All
  int selected_suit_ = 0;   // 0 = All, 1 = ds, 2 = ss, 3 = 3s/mono, 4 = r
  QString search_query_;
  int sort_mode_ = 0;       // 0 = Aggressive %, 1 = Call %, 2 = Fold %, 3 = Reach Combos, 4 = Rank

  QVariantList decision_nodes_;
  QVariantList mtt_seats_;
  QString selected_mtt_seat_;
  QVariantList seat_nodes_;
  QVariantList tree_breadcrumbs_;
  std::vector<TreeStep> tree_path_;
  QVariantList current_actions_;
  QVariantList category_rows_;
  QVariantList nlhe_matrix_cells_;
  QString active_node_title_;
  QString active_player_;
  double active_reach_pct_ = 100.0;
  int filtered_hand_count_ = 0;
  double filtered_combos_ = 0.0;
  double filtered_pct_ = 100.0;
  QVariantList filtered_actions_;

  struct LibrarySim {
    QString format;       // "NLHE Heads-Up" or "PLO4 Heads-Up"
    QString label;        // e.g. "100bb", "100bb · 0.25 Ante", "200bb · Deep"
    QString sublabel;     // e.g. "184f · iter 182"
    QString dir_path;     // directory path
    QString load_path;    // file path to pass to loadCheckpoint
    int sort_key = 0;
  };
  std::vector<LibrarySim> library_sims_;
  QStringList library_formats_;
  QString selected_format_ = QStringLiteral("NLHE Heads-Up");
  QString active_sim_dir_;

  PreflopHandListModel hand_list_;
};

}  // namespace studio
