#pragma once

#include "StarInventory.hpp"
#include "StarInteractionTypes.hpp"
#include "StarRenderer.hpp"
#include "StarItemDescriptor.hpp"
#include "StarGameTypes.hpp"
#include "StarInterfaceCursor.hpp"
#include "StarMainInterfaceTypes.hpp"
#include "StarWarping.hpp"
#include "StarDrawable.hpp"

#include <functional>

namespace Star {

STAR_CLASS(UniverseClient);
STAR_CLASS(WorldPainter);
STAR_CLASS(Item);
STAR_CLASS(Chat);
STAR_CLASS(ClientCommandProcessor);
STAR_CLASS(OptionsMenu);
STAR_CLASS(WirePane);
STAR_CLASS(ActionBar);
STAR_CLASS(TeamBar);
STAR_CLASS(StatusPane);
STAR_CLASS(ContainerPane);
STAR_CLASS(CraftingPane);
STAR_CLASS(MerchantPane);
STAR_CLASS(CodexInterface);
STAR_CLASS(SongbookInterface);
STAR_CLASS(QuestLogInterface);
STAR_CLASS(AiInterface);
STAR_CLASS(PopupInterface);
STAR_CLASS(ConfirmationDialog);
STAR_CLASS(JoinRequestDialog);
STAR_CLASS(TeleportDialog);
STAR_CLASS(LabelWidget);
STAR_CLASS(Cinematic);
STAR_CLASS(NameplatePainter);
STAR_CLASS(QuestIndicatorPainter);
STAR_CLASS(RadioMessagePopup);
STAR_CLASS(Quest);
STAR_CLASS(QuestTrackerPane);
STAR_CLASS(ContainerInteractor);
STAR_CLASS(ScriptPane);
STAR_CLASS(ChatBubbleManager);
STAR_CLASS(CanvasWidget);

STAR_STRUCT(GuiMessage);
STAR_CLASS(MainInterface);

struct GuiMessage {
  GuiMessage();
  GuiMessage(String const& message, float cooldown, float spring = 0);

  String message;
  float cooldown;
  float springState;
};

class MainInterface {
public:
  enum RunningState {
    Running,
    ReturnToTitle
  };

  MainInterface(UniverseClientPtr client, WorldPainterPtr painter, CinematicPtr cinematicOverlay);

  ~MainInterface();

  RunningState currentState() const;

  MainInterfacePaneManager* paneManager();

  bool escapeDialogOpen() const;
  bool inventoryOpen() const;
  bool actionWheelOpen() const;

  void setMobilePaused(bool paused);
  void setMobilePauseResumeHandler(std::function<void()> cb);
  void setHideTopRightMainBar(bool hide);

  struct MobileLockCandidate {
    EntityId entityId = NullEntityId;
    bool isHostile = true;
    bool isSelected = false;
    bool reachable = false;
    float healthRatio = 1.0f;
    float distance = 0.0f;
    String label;
    List<Drawable> portrait;
  };

  void setMobileTargetWheelCandidates(List<MobileLockCandidate> candidates);
  void setMobileTargetSelectHandler(std::function<void(EntityId, bool)> handler);
  // Placement of the in-game Target Lock wheel (normPos is in top-down
  // normalized touch-layout coordinates, as edited in the touch preview).
  void setMobileTargetWheelConfig(bool enabled, Vec2F normPos, float size, bool vertical);

  // Last non-essential custom bar slot held by the player, restored by the
  // Matter Manipulator wheel's "Holster" hub.
  void setLastCustomBarIndex(CustomBarIndex index);

  // Block placement [FG / BG] layer pill.
  void setBuildingHudVisible(bool visible);
  bool buildPlaceBackground() const;

  // Matter Manipulator mini-astrolabe (driven by the mobile MM touch button).
  void handleMmWheelEvent(bool open, bool confirm, bool cancel, Vec2F const& direction, Vec2F const& anchorNorm);
  bool mmWheelOpen() const;

  void openCraftingWindow(Json const& config, EntityId sourceEntityId = NullEntityId);
  void openMerchantWindow(Json const& config, EntityId sourceEntityId = NullEntityId);
  void togglePlainCraftingWindow();

  bool windowsOpen() const;
  bool pointHitsHud(Vec2F const& mousePos) const;
  bool pointInScrollableArea(Vec2F const& mousePos) const;

  MerchantPanePtr activeMerchantPane() const;

  // Return true if this event was consumed or should be handled elsewhere.
  bool handleInputEvent(InputEvent const& event);
  // Return true if mouse / keyboard events are currently locked here
  bool inputFocus() const;
  // If input is focused, should MainInterface also accept text input events?
  bool textInputActive() const;
  void handleInteractAction(InteractAction interactAction);

  void preUpdate(float dt);
  // Handles incoming client messages, aims main player, etc.
  void update(float dt);

  // Render things e.g. quest indicators that should be drawn in the world
  // behind interface e.g. chat bubbles
  void renderInWorldElements();
  void render();

  // Sim-overlap support (Switch): true when the whole HUD can render this
  // frame purely from recorded primitives and update-time cached state --
  // i.e. without reading any live game state -- so it may safely run while
  // the sim tick is still executing on the worker thread. setHudForceReplay
  // arms that pure-replay mode for the current frame's render() calls.
  bool hudSafeToReplay() const;
  void setHudForceReplay(bool force);
  // Retained-HUD support: when the cursor is drawn separately (live, outside
  // the HUD overlay buffer so it never lags), render() skips it and the host
  // calls renderCursorOverlay() after compositing the overlay.
  void setCursorDrawnSeparately(bool separate);
  void renderCursorOverlay();

  Vec2F cursorWorldPosition() const;

  bool isDebugDisplayed();

  void doChat(String const& chat, bool addToHistory);

  void queueMessage(String const& message, Maybe<float> cooldown, float spring);
  void queueMessage(String const& message);

  void queueItemPickupText(ItemPtr const& item);
  void queueJoinRequest(pair<String, RpcPromiseKeeper<P2PJoinRequestReply>> request);

  bool fixedCamera() const;
  bool hudVisible() const;
  void setHudVisible(bool visible = true);

  void warpToOrbitedWorld(bool deploy = false);
  void warpToOwnShip();
  void warpTo(WarpAction const& warpAction);

  CanvasWidgetPtr fetchCanvas(String const& canvasName, bool ignoreInterfaceScale = false);

  ClientCommandProcessorPtr commandProcessor() const;

  struct ScriptPaneInfo {
    ScriptPanePtr scriptPane;
    Json config;
    EntityId sourceEntityId;
    bool visible;
    Vec2I position;
  };

  void takeScriptPanes(List<ScriptPaneInfo>& out);
  void reviveScriptPanes(List<ScriptPaneInfo>& panes);
  void displayDefaultPanes();
private:
  enum class ActionWheelAction {
    Inventory,
    Crafting,
    Codex,
    QuestLog,
    Collections,
    Chat,
    MatterManipulator,
    SwapHotbar,
    Deploy,
    BeamDown,
    EscapeMenu
  };

  struct ActionWheelItem {
    ActionWheelAction action;
    Maybe<SelectedActionBarLocation> inventoryLocation;
    String label;
    String icon;
    ItemPtr primaryItem;
    ItemPtr secondaryItem;
    bool enabled = true;
    float iconScale = 1.0f;
  };

  PanePtr createEscapeDialog();
  PanePtr createOsbmQuickMenu();
  void initHttpTrustDialog();

  float interfaceScale() const;
  unsigned windowHeight() const;
  unsigned windowWidth() const;
  Vec2F mainBarPosition() const;

  void renderBreath();
  void renderMessages();
  void renderMonsterHealthBar();
  void renderSpecialDamageBar();
  void renderMainBar();
  void renderActionWheel();
  void renderMobilePauseBadge();
  void renderInventoryQuickDock();
  void renderMobileTargetWheel();
  void renderBuildingModeBadge();
  void renderManipulatorWheel();
  void renderWindows();
  void renderDebug();

  void actionWheelMetrics(Vec2F& center, float& outerRadius, float& innerRadius) const;
  RectF mobilePauseBadgeRect() const;
  RectF invDockPanelRect() const;
  RectF invDockCellRect(size_t cellIndex) const;

  struct MobileTargetMedallion {
    EntityId entityId = NullEntityId;
    bool isHostile = true;
    Vec2F center;
    float radius = 0.0f;
    RectF badgeRect;
    size_t candidateIndex = 0;
  };
  List<MobileTargetMedallion> mobileTargetWheelLayout() const;
  bool mobileTargetWheelVisible() const;

  bool buildingModeBadgeVisible() const;
  RectF buildingModeBadgeRect() const;

  struct MmWheelItem {
    String label;
    Maybe<EssentialItem> essential;
    bool upgrade = false;
    ItemPtr item;
    String icon;
    bool enabled = true;
  };
  List<MmWheelItem> mmWheelItems() const;
  void mmWheelMetrics(Vec2F& center, float& outerRadius, float& innerRadius) const;
  // Returns the sector under the given offset from the wheel center, or none
  // for the hub / outside region.
  Maybe<size_t> mmWheelSectorAt(Vec2F const& offset, float outerRadius, float innerRadius, size_t count) const;
  bool mmWheelHolsterAvailable() const;
  void activateMmWheelSector(size_t index);
  void activateMmWheelHub();
  void closeMmWheel();

  void drawFittedItemIcon(ItemPtr const& item, Vec2F const& center, float maxDrawSize, bool secondaryIcon, Vec4B tint, bool drawBorder = true);

  void updateCursor();
  void renderCursor();

  bool overButton(PolyI const& buttonPoly, Vec2F const& mousePos) const;

  bool overlayClick(Vec2F const& mousePos, MouseButton mouseButton);
  bool handleActionWheelEvent(ActionWheelEvent const& event);
  bool handleDirectionalAimEvent(DirectionalAimEvent const& event);
  List<ActionWheelItem> actionWheelItems() const;
  List<ActionWheelItem> inventoryWheelItems() const;
  List<ActionWheelItem> activeActionWheelItems() const;
  void updateActionWheelSelection(Vec2F const& direction);
  void activateActionWheelSelection();
  void activateActionWheelAction(ActionWheelAction action);
  void activateInventoryWheelLocation(SelectedActionBarLocation const& location);

  void displayScriptPane(ScriptPanePtr& scriptPane, EntityId sourceEntity);

  GuiContext* m_guiContext{nullptr};
  MainInterfaceConfigConstPtr m_config;
  InterfaceCursor m_cursor;

  RunningState m_state{Running};

  UniverseClientPtr m_client;
  WorldPainterPtr m_worldPainter;
  CinematicPtr m_cinematicOverlay;

  MainInterfacePaneManager m_paneManager;

  QuestLogInterfacePtr m_questLogInterface;

  InventoryPanePtr m_inventoryWindow;
  CraftingPanePtr m_plainCraftingWindow;
  CraftingPanePtr m_craftingWindow;
  MerchantPanePtr m_merchantWindow;
  CodexInterfacePtr m_codexInterface;
  OptionsMenuPtr m_optionsMenu;
  ContainerPanePtr m_containerPane;
  PopupInterfacePtr m_popupInterface;
  ConfirmationDialogPtr m_confirmationDialog;
  JoinRequestDialogPtr m_joinRequestDialog;
  TeleportDialogPtr m_teleportDialog;
  QuestTrackerPanePtr m_questTracker;
  ScriptPanePtr m_mmUpgrade;
  ScriptPanePtr m_collections;
  Map<EntityId, PanePtr> m_interactionScriptPanes;

  StringMap<CanvasWidgetPtr> m_canvases;

  ChatPtr m_chat;
  ClientCommandProcessorPtr m_clientCommandProcessor;
  RadioMessagePopupPtr m_radioMessagePopup;
  // Tracks time since the last radio-message interrupt request so that a
  // continuous (per-frame) stream of requests is treated as a single deliberate
  // interrupt rather than repeatedly dismissing every message. Large initial
  // value so the first genuine interrupt is honored immediately.
  float m_timeSinceRadioInterruptRequest = 1000.0f;
  WirePanePtr m_wireInterface;

  ActionBarPtr m_actionBar;
  Vec2F m_cursorScreenPos{};

  // Frame counter for the every-Nth-frame special-damage-bar entity scan.
  uint64_t m_specialBarScanCounter = 0;

  bool m_hudForceReplay = false;
  // Under-load throttle state for the in-world painter updates (see update()).
  int64_t m_lastPainterUpdateTimeUs = 0;
  uint64_t m_painterUpdateCounter = 0;
  float m_pendingPainterDt = 0.0f;
  bool m_cursorDrawnSeparately = false;
  // paneManager version captured by the last full HUD render, to detect a
  // pane set change that would make a composited stale HUD frame show a
  // closed pane (or miss a new one).
  uint64_t m_hudRenderedPanesVersion = 0;
  // Whether an inventory drag is in progress, cached during update() so the
  // pure-replay render path can decide without touching the live inventory.
  bool m_cursorDraggingCached = false;

  // Under-load replay cache for the HUD bar group (see render()).
  List<Renderer::RecordedSegment> m_barsRecording;
  int64_t m_barsRecordingFrame = 0;
  int64_t m_barsRenderFrame = 0;
  int64_t m_lastBarsRenderTimeUs = 0;
  float m_lastBarsInterfaceScale = 0.0f;
  Vec2I m_cursorScreenIPos{};
  bool m_cursorVisible = true;
  ItemSlotWidgetPtr m_cursorItem;
  Maybe<String> m_cursorTooltip;

  LabelWidgetPtr m_planetText;
  GameTimer m_planetNameTimer;

  GameTimer m_debugSpatialClearTimer;
  GameTimer m_debugMapClearTimer;
  RectF m_debugTextRect{RectF::null()};

  NameplatePainterPtr m_nameplatePainter;
  QuestIndicatorPainterPtr m_questIndicatorPainter;
  ChatBubbleManagerPtr m_chatBubbleManager;

  bool m_disableHud = false;
  bool m_actionWheelActive = false;
  bool m_actionWheelPointerDown = false;
  ActionWheelType m_actionWheelType = ActionWheelType::Actions;
  Maybe<size_t> m_actionWheelSelection;
  Vec2F m_actionWheelDirection;
  bool m_mobileDirectionalAimActive = false;

  bool m_mobilePaused = false;
  bool m_mobilePauseBadgePointerDown = false;
  std::function<void()> m_mobilePauseResumeHandler;
  bool m_hideTopRightMainBar = false;

  bool m_invDockSecondary = false;
  bool m_invDockClearMode = false;
  bool m_invDockPointerDown = false;

  List<MobileLockCandidate> m_mobileLockCandidates;
  std::function<void(EntityId, bool)> m_mobileTargetSelectHandler;
  Maybe<EntityId> m_mobileTargetWheelPointerId;
  bool m_mobileTargetWheelEnabled = true;
  Vec2F m_mobileTargetWheelPos{0.76f, 0.15f};
  float m_mobileTargetWheelSize = 1.0f;
  bool m_mobileTargetWheelVertical = false;

  bool m_buildingHudVisible = false;
  bool m_buildPlaceBackground = false;
  bool m_buildBadgePointerDown = false;

  bool m_mmWheelActive = false;
  Vec2F m_mmWheelAnchorNorm{0.945f, 0.14f};
  Maybe<size_t> m_mmWheelSelection;
  bool m_mmWheelPointerDown = false;
  Maybe<CustomBarIndex> m_lastCustomBarIndex;

  String m_lastCommand;

  LinkedList<GuiMessagePtr> m_messages;
  HashMap<ItemDescriptor, std::pair<size_t, GuiMessagePtr>> m_itemDropMessages;
  unsigned m_messageOverflow{};
  GuiMessagePtr m_overflowMessage;

  List<pair<String, RpcPromiseKeeper<P2PJoinRequestReply>>> m_queuedJoinRequests;

  EntityId m_lastMouseoverTarget{NullEntityId};
  GameTimer m_stickyTargetingTimer;
  int m_portraitScale{};

  HashMap<EntityId, float> m_specialDamageBars;

  ContainerInteractorPtr m_containerInteractor;
};

}
