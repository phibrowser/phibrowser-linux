// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The tab operations a menu row runs: close several, duplicate, move to
// another Space (Mac Tab+Sidebar.swift:54-479, SpaceManager.swift:6000-6041).
// Moved out of linux_shell_menus.cc.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/i18n.h"
#include "client/kiosk_space_transfer.h"
#include "client/linux_shell_controller.h"
#include "client/menu_specs.h"
#include "client/overlay_content.h"
#include "client/shell_json.h"
#include "client/space_model.h"
#include "client/tab_backend.h"
#include "client/tab_state.h"

namespace phi_client {

namespace {

DialogButton Button(const char* id, std::string_view label, bool is_default) {
  DialogButton button;
  button.id = id;
  button.label = std::string(label);
  button.is_default = is_default;
  return button;
}

const TabItem* FindTab(const std::vector<TabItem>& tabs, int32_t id) {
  for (const TabItem& tab : tabs) {
    if (tab.id == id) {
      return &tab;
    }
  }
  return nullptr;
}

}  // namespace

void LinuxShellController::CloseTabsOf(int64_t instance,
                                       const std::vector<int32_t>& tabs) {
  if (AskInsteadOfClosingLastTabs(instance, tabs)) {
    return;  // The last tabs of an Incognito Space.
  }
  // The framework has no batch close: one by one, ids stay valid while the
  // strip shifts (CloseTabById).
  for (int32_t tab : tabs) {
    tab_backend_->CloseTab(instance, tab);
  }
}

void LinuxShellController::DuplicateTab(int64_t instance, int32_t tab) {
  Window* window = WindowOfInstance(instance);
  const TabItem* item = window ? FindTab(window->state.tabs, tab) : nullptr;
  // Mac: no address, nothing (Tab+Sidebar.swift:786-789).
  if (!item || item->url.empty()) {
    return;
  }
  const std::string url = item->url;
  tab_backend_->OpenTab(instance, url);
}

void LinuxShellController::NewTabGroupFor(int64_t instance, int32_t tab) {
  Window* window = WindowOfInstance(instance);
  const TabItem* item = window ? FindTab(window->state.tabs, tab) : nullptr;
  // Only a normal tab that is in no group (Mac Tab+Sidebar.swift:824-833).
  if (!item || !item->group_id.empty()) {
    return;
  }
  tab_backend_->CreateTabGroup(instance, tab);
}

void LinuxShellController::AddTabToGroupFor(int64_t instance,
                                            int32_t tab,
                                            const std::string& group) {
  Window* window = WindowOfInstance(instance);
  const TabItem* item = window ? FindTab(window->state.tabs, tab) : nullptr;
  // A tab of the normal list, and a group the window still has; the same
  // call adds a tab that is in no group and moves one that is in another
  // (Mac addTabsToGroup, Tab+Sidebar.swift:1072-1092).
  if (!item || item->group_id == group || !FindGroup(instance, group)) {
    return;
  }
  tab_backend_->AddTabToGroup(instance, group, tab);
}

void LinuxShellController::MoveTabToNewGroupFor(int64_t instance, int32_t tab) {
  Window* window = WindowOfInstance(instance);
  const TabItem* item = window ? FindTab(window->state.tabs, tab) : nullptr;
  // Only a grouped tab (Mac createGroupFromTabs, Tab+Sidebar.swift:1050-1069).
  if (!item || item->group_id.empty()) {
    return;
  }
  tab_backend_->CreateTabGroup(instance, tab);
}

void LinuxShellController::RemoveTabFromGroupFor(int64_t instance,
                                                 int32_t tab) {
  Window* window = WindowOfInstance(instance);
  const TabItem* item = window ? FindTab(window->state.tabs, tab) : nullptr;
  // Only a grouped tab (Mac removeTabsFromGroup, Tab+Sidebar.swift:1095-1110).
  if (!item || item->group_id.empty()) {
    return;
  }
  tab_backend_->RemoveTabFromGroup(instance, tab);
}

// --- Split view -------------------------------------------------------------

void LinuxShellController::SplitWithCurrent(int64_t instance, int32_t tab) {
  Window* window = WindowOfInstance(instance);
  if (!window) {
    return;
  }
  // The route again, from the list as it is now (Mac performSplitAction
  // resolves it on invocation, Tab.swift:818-821).
  const std::vector<TabItem> pinned = FocusedPinnedTabs(window->shell);
  const SplitRoute route = RouteSplitWithCurrent(
      window->state.tabs, window->state.splits, tab, pinned);
  if (route.active == 0) {
    return;
  }
  // A pinned tab or split with the focus is made a normal one first (Mac
  // makeTabNormalOpened, Tab.swift:943-945; makeSplitNormalOpened,
  // BrowserState+Split.swift:1116); a split that stays pinned takes no tab.
  if (!pinned.empty() &&
      !pinned_bookmarks_.FreeForNewPane(window->shell, instance, route.active,
                                        TopOfNormalList(*window))) {
    return;
  }
  if (!route.split.empty()) {
    // Mac .joinFocusedSplit: addTabToSplit (Tab.swift:875-881,
    // BrowserState+Split.swift:1068-1080). The framework moves the tab next
    // to the split and into its group; the active pane stays active.
    tab_backend_->AddTabToSplit(instance, route.split, tab, route.slot);
    return;
  }
  // Mac createSplit(leftTabId: focused, rightTabId: pressed, .vertical)
  // (Tab.swift:869-876). The active tab keeps its place and group; the
  // pressed one comes right after it (the decision of t8, 11-30).
  // A refused move would let the strip order put the pressed tab left: no
  // split then.
  if (PlaceRightAfter(*tab_backend_, instance, tab, route.active)) {
    tab_backend_->CreateSplit(instance, route.active, tab, false);
  }
}

void LinuxShellController::SplitByDrop(int64_t instance,
                                       int32_t tab,
                                       int32_t target,
                                       int32_t slot) {
  Window* window = WindowOfInstance(instance);
  if (!window || tab == target) {
    return;
  }
  // In no group and no split: Mac asks for one group of both and for no split
  // of the dragged tab (SidebarTabListViewController.swift:3430-3435,
  // BrowserState+Split.swift:1142-1150); a drop on a group's rows is a move.
  const auto alone = [](const TabItem* item) {
    return item && item->group_id.empty() && item->split_id.empty();
  };
  // As the strip is now: the list the page drew may lag it, and a move beside a
  // tab that has since joined a split or a group ends elsewhere.
  const auto alone_now = [&](int32_t id) {
    TabsSnapshot now;
    return tab_backend_->Snapshot(instance, &now) &&
           alone(FindTab(now.items, id));
  };
  const TabItem* over = FindTab(window->state.tabs, target);
  if (!over || !alone(FindTab(window->state.tabs, tab))) {
    return;
  }
  if (!over->split_id.empty()) {
    const std::vector<TabSplit>& splits = window->state.splits;
    const auto split = std::ranges::find(splits, over->split_id, &TabSplit::id);
    if (split == splits.end() || split->tabs.size() >= kMaxSplitPanes ||
        !over->group_id.empty()) {
      return;
    }
    // Copied: a call may re-enter and replace the list.
    const std::string id = split->id;
    const int32_t last = static_cast<int32_t>(split->tabs.size());
    if (alone_now(tab)) {
      tab_backend_->AddTabToSplit(instance, id, tab, std::clamp(slot, 0, last));
    }
    return;
  }
  if (!alone(over) || slot < 0 || slot > 1 || !alone_now(tab) ||
      !alone_now(target)) {
    return;
  }
  // The framework's split takes the panes in strip order and keeps the first
  // tab it is given active: the dragged one goes to its side first (Mac's
  // createSplit lines both up around the target in one call,
  // SidebarTabListViewController.swift:2717-2722).
  const bool placed =
      slot == 0 ? tab_backend_->MoveTabBefore(instance, tab, target)
                : PlaceRightAfter(*tab_backend_, instance, tab, target);
  if (placed) {
    tab_backend_->CreateSplit(instance, tab, target, false);
  }
}

void LinuxShellController::OpenAsSplit(int64_t instance, int32_t tab) {
  Window* window = WindowOfInstance(instance);
  const TabItem* item = window ? FindTab(window->state.tabs, tab) : nullptr;
  // Mac openNewTabAsSplit refuses a partner in a split
  // (BrowserState+Split.swift:1985).
  if (!item || !item->split_id.empty()) {
    return;
  }
  // A new tab page in the foreground (Mac createTab("chrome://newtab",
  // focusAfterCreate: true), :2056-2066), whatever "New tab behavior" says,
  // beside its partner (OpenNewTabAsSplit).
  OpenNewTabAsSplit(*tab_backend_, instance, tab, "");
}

int32_t LinuxShellController::SplitWithNewTabAnchor(
    phi_framework::ShellId shell) {
  Window* window = FindWindow(shell);
  // Mac canSplitFocusedTabWithNewTab (BrowserState+Split.swift:1878-1883):
  // not in placeholder mode, not while the Group Overview shows.
  if (!window || window->placeholder.count(window->presented) != 0 ||
      !group_overview_.ShownGroup(shell).empty()) {
    return 0;
  }
  // The normal list: a pinned tab's or a bookmark's tab is not in it. A pane
  // of a split with room counts (:1881-1882). A pinned tab and a pane of a
  // live pinned split count too: either is made a normal one before the pane
  // is added (makeTabNormalOpened, :1904; openNewTabIntoSplit, :2052-2054).
  // A bookmark's tab or split does not.
  const auto with_room = [window](int32_t tab) {
    const TabSplit* split = FindSplitOfTab(window->state.splits, tab);
    return split && split->tabs.size() < kMaxSplitPanes ? tab : 0;
  };
  for (const TabItem& tab : window->state.tabs) {
    if (tab.active) {
      return tab.split_id.empty() ? tab.id : with_room(tab.id);
    }
  }
  for (const TabItem& pane : FocusedPinnedTabs(shell)) {
    if (pane.active) {
      return pane.split_id.empty() ? pane.id : with_room(pane.id);
    }
  }
  return 0;
}

std::vector<TabItem> LinuxShellController::FocusedPinnedTabs(
    phi_framework::ShellId shell) {
  std::vector<TabItem> panes;
  Window* window = FindWindow(shell);
  if (!window) {
    return panes;
  }
  const std::vector<TabItem>& items = window->tabs.state().items;
  const auto active =
      std::find_if(items.begin(), items.end(),
                   [](const TabItem& item) { return item.active; });
  if (active == items.end() || FindTab(window->state.tabs, active->id) ||
      !pinned_bookmarks_.IsPinnedWhole(shell, active->id)) {
    return panes;
  }
  for (const TabItem& item : items) {
    if (item.id == active->id ||
        (!item.split_id.empty() && item.split_id == active->split_id)) {
      panes.push_back(item);
    }
  }
  return panes;
}

int32_t LinuxShellController::TopOfNormalList(const Window& window) const {
  return window.state.tabs.empty() ? 0 : window.state.tabs.front().id;
}

void LinuxShellController::SplitWithNewTab(phi_framework::ShellId shell,
                                           int64_t instance) {
  Window* window = FindWindow(shell);
  const int32_t tab = SplitWithNewTabAnchor(shell);
  if (!window || window->presented != instance || tab == 0) {
    return;
  }
  const bool pinned = !FocusedPinnedTabs(shell).empty();
  const int32_t top = TopOfNormalList(*window);
  // Copies: the calls below re-enter.
  std::string id;
  int slot = 0;
  if (const TabSplit* split = FindSplitOfTab(window->state.splits, tab)) {
    id = split->id;
    const auto at = std::find(split->tabs.begin(), split->tabs.end(), tab);
    slot = static_cast<int>(at - split->tabs.begin()) + 1;
  }
  // A pinned tab or split is made a normal one first, or no pane is added
  // (Mac splitFocusedTabWithNewTab, BrowserState+Split.swift:1904;
  // openNewTabIntoSplit, :2052-2054).
  if (pinned && !pinned_bookmarks_.FreeForNewPane(shell, instance, tab, top)) {
    return;
  }
  if (id.empty()) {
    // In no split: "Open as Split" of the focused tab (Mac :1903-1906).
    OpenNewTabAsSplit(*tab_backend_, instance, tab, "");
    return;
  }
  // A pane: a new tab page in the foreground joins its split right after it
  // (Mac :1896-1900, openNewTabIntoSplit :2052), whatever "New tab behavior"
  // says.
  const int32_t opened = tab_backend_->OpenTab(instance, "");
  if (opened != 0) {
    tab_backend_->AddTabToSplit(instance, id, opened, slot);
  }
}

// --- The split's menu -------------------------------------------------------

const TabSplit* LinuxShellController::SplitOfTab(int64_t instance,
                                                 int32_t tab) {
  Window* window = WindowOfInstance(instance);
  if (!window || window->presented != instance) {
    return nullptr;
  }
  return FindSplitOfTab(window->state.splits, tab);
}

void LinuxShellController::DuplicateSplit(int64_t instance, int32_t tab) {
  const TabSplit* split = SplitOfTab(instance, tab);
  if (!split || split->tabs.size() < 2) {
    return;
  }
  const bool horizontal = split->horizontal;
  const std::vector<TabItem>& items =
      WindowOfInstance(instance)->tabs.state().items;
  // Mac: every pane's address, or nothing (Tab+Sidebar.swift:1114-1127).
  // Copies: the calls below re-enter.
  std::vector<std::string> urls;
  for (int32_t pane : split->tabs) {
    const TabItem* item = FindTab(items, pane);
    if (!item || item->url.empty()) {
      return;
    }
    urls.push_back(item->url);
  }
  // Mac openURLsAsSplit, shared with a split bookmark's press
  // (OpenPagesAsSplit).
  OpenPagesAsSplit(*tab_backend_, instance, urls, horizontal);
}

void LinuxShellController::ReverseSplitOf(int64_t instance, int32_t tab) {
  if (const TabSplit* split = SplitOfTab(instance, tab)) {
    tab_backend_->ReverseSplit(instance, std::string(split->id));
  }
}

void LinuxShellController::ConvertSplitOf(int64_t instance, int32_t tab) {
  if (const TabSplit* split = SplitOfTab(instance, tab)) {
    tab_backend_->SetSplitLayout(instance, std::string(split->id),
                                 !split->horizontal);
  }
}

void LinuxShellController::RemoveSplitOf(int64_t instance, int32_t tab) {
  if (const TabSplit* split = SplitOfTab(instance, tab)) {
    tab_backend_->RemoveSplit(instance, std::string(split->id));
  }
}

void LinuxShellController::MoveFocusedPaneOf(int64_t instance,
                                             int32_t tab,
                                             int step) {
  const TabSplit* split = SplitOfTab(instance, tab);
  if (!split) {
    return;
  }
  // The focused pane and its slot are read now, when the row is chosen. Mac
  // keeps the pane focused when the menu opened (Tab+Sidebar.swift:237,
  // :250) and reads only its slot again (:1189-1202): the two differ only
  // when the focus moves while the menu is open. The slot
  // must be inside the split (BrowserState+Split.swift:1133-1140).
  const size_t slot =
      FocusedSlot(*split, WindowOfInstance(instance)->tabs.state().items);
  const size_t count = split->tabs.size();
  if (slot >= count || (step < 0 && slot == 0) ||
      (step > 0 && slot + 1 >= count)) {
    return;
  }
  const int32_t pane = split->tabs[slot];
  tab_backend_->MoveTabInSplit(instance, pane, static_cast<int>(slot) + step);
}

void LinuxShellController::TakePaneOutOfSplit(int64_t instance, int32_t tab) {
  const TabSplit* split = SplitOfTab(instance, tab);
  if (!split) {
    return;
  }
  if (split->tabs.size() == 2) {
    tab_backend_->RemoveSplit(instance, std::string(split->id));
    return;
  }
  tab_backend_->RemoveTabFromSplit(instance, tab);
}

// --- Tab groups ------------------------------------------------------------

const TabGroup* LinuxShellController::FindGroup(int64_t instance,
                                                const std::string& group) {
  Window* window = WindowOfInstance(instance);
  if (!window || window->presented != instance) {
    return nullptr;
  }
  for (const TabGroup& candidate : window->state.groups) {
    if (candidate.id == group) {
      return &candidate;
    }
  }
  return nullptr;
}

void LinuxShellController::SetGroupCollapsed(int64_t instance,
                                             const std::string& group,
                                             bool collapsed) {
  if (!FindGroup(instance, group)) {
    return;
  }
  // The interface refuses to collapse a group that holds every tab of the
  // Browser; Mac opens a fresh foreground tab first, outside the group, and
  // then collapses (TabGroupsProxy::SetTabGroupCollapsed,
  // tab_groups_proxy.cc:1359-1361: AddTabAt(GURL(), -1, true)). The strip
  // counts for this: a pinned or bookmark tab is a strip tab outside the
  // group. The new tab does not look at "New tab behavior".
  if (collapsed && GroupHoldsEveryTab(instance, group) &&
      tab_backend_->OpenTab(instance, "") == 0) {
    return;
  }
  tab_backend_->SetTabGroupCollapsed(instance, group, collapsed);
}

bool LinuxShellController::GroupHoldsEveryTab(int64_t instance,
                                              const std::string& group) {
  Window* window = WindowOfInstance(instance);
  if (!window || window->tabs.state().items.empty()) {
    return false;
  }
  for (const TabItem& tab : window->tabs.state().items) {
    if (tab.group_id != group) {
      return false;
    }
  }
  return true;
}

void LinuxShellController::ToggleGroupCollapsed(int64_t instance,
                                                const std::string& group) {
  if (const TabGroup* listed = FindGroup(instance, group)) {
    SetGroupCollapsed(instance, group, !listed->collapsed);
  }
}

void LinuxShellController::CloseGroup(int64_t instance,
                                      const std::string& group) {
  if (!FindGroup(instance, group)) {
    return;
  }
  // No question (Mac SidebarTabListViewController.swift:4277-4291), but an
  // Incognito Space that would lose its last tabs asks as a tab's close does.
  std::vector<int32_t> members;
  Window* window = WindowOfInstance(instance);
  for (const TabItem& tab : window->tabs.state().items) {
    if (tab.group_id == group) {
      members.push_back(tab.id);
    }
  }
  if (!AskInsteadOfClosingLastTabs(instance, members)) {
    tab_backend_->CloseTabGroup(instance, group);
  }
}

void LinuxShellController::SetGroupColor(int64_t instance,
                                         const std::string& group,
                                         const std::string& color) {
  if (FindGroup(instance, group)) {
    tab_backend_->SetTabGroupColor(instance, group, color);
  }
}

void LinuxShellController::UngroupGroup(int64_t instance,
                                        const std::string& group) {
  if (FindGroup(instance, group)) {
    tab_backend_->UngroupTabGroup(instance, group);
  }
}

void LinuxShellController::NewTabInGroup(int64_t instance,
                                         const std::string& group) {
  if (!FindGroup(instance, group)) {
    return;
  }
  // Mac opens the new tab page in the foreground as the last member
  // (TabGroupsProxy::CreateTabInGroup) and does not look at "New tab
  // behavior"; the interface has no such call: open at the end of the strip,
  // stand before the tab that follows the group so that joining makes it the
  // last member, then join.
  const int32_t tab = tab_backend_->OpenTab(instance, "");
  if (tab == 0) {
    return;
  }
  TabsSnapshot now;
  if (tab_backend_->Snapshot(instance, &now)) {
    int32_t after = 0;
    bool in_group = false;
    for (const TabItem& item : now.items) {
      if (item.id == tab) {
        continue;
      }
      if (in_group && item.group_id != group) {
        after = item.id;
        break;
      }
      in_group = item.group_id == group;
    }
    if (after != 0) {
      tab_backend_->PlaceNewTabBefore(instance, tab, after);
    }
  }
  tab_backend_->AddTabToGroup(instance, group, tab);
}

void LinuxShellController::PutTabFirstInGroup(int64_t instance,
                                              const std::string& group,
                                              int32_t tab) {
  // The framework's strip as it is now (the window's model has not heard of
  // the new tab yet).
  TabsSnapshot now;
  if (!tab_backend_->Snapshot(instance, &now)) {
    return;
  }
  for (const TabItem& item : now.items) {
    if (item.id != tab && item.group_id == group) {
      // Before the group's first member (a grouped anchor is never joined by
      // this call), then joined: a tab joining from before a group is its
      // first member. Explicit, so "Open new tabs" does not matter.
      tab_backend_->PlaceNewTabBefore(instance, tab, item.id);
      tab_backend_->AddTabToGroup(instance, group, tab);
      return;
    }
  }
}

void LinuxShellController::AskRenameGroup(phi_framework::ShellId shell,
                                          int64_t instance,
                                          const std::string& group) {
  const TabGroup* listed = FindGroup(instance, group);
  if (!listed) {
    return;
  }
  int count = 0;
  for (const TabItem& tab : WindowOfInstance(instance)->state.tabs) {
    count += tab.group_id == group ? 1 : 0;
  }
  DialogSpec dialog;
  dialog.title = std::string(i18n::T("sidebar.tabGroupRenameDialog.title"));
  dialog.body =
      std::string(i18n::T("sidebar.tabGroupRenameDialog.autoNameHint"));
  dialog.buttons = {
      Button("cancel", i18n::T("app.renameSpaceDialog.cancelButton"), false),
      Button("save", i18n::T("sidebar.tabGroupRenameDialog.saveButton"), true)};
  // The field starts with the group's own title, its placeholder is the
  // automatic name (Mac TabGroupSidebarItem.swift:190-227).
  dialog.field =
      DialogField{listed->title, true, GroupAutoName(*listed, count)};
  overlay_manager_.OpenDialog(
      shell, std::move(dialog),
      [this, instance, group](const OverlayResult& result) {
        // Gone while the dialog was open: nothing is sent. Empty text is sent
        // as it is: the group then shows its automatic name.
        if (result.kind == OverlayResult::Kind::kButton &&
            result.id == "save" && FindGroup(instance, group)) {
          tab_backend_->RenameTabGroup(instance, group, result.text);
        }
      });
}

// Mac: SpaceManager.swift:6420-6542. A pending browser or a parked
// window can arrive after either end of the transfer has changed.
struct LinuxShellController::KioskTransfer {
  uint64_t store;
  int64_t source;
  int32_t tab;
  phi_framework::ShellId shell;
  std::string space;
  std::string profile;
  int64_t original;
  KioskSpaceTransfer action;
  std::string url;
  LinuxShellController* owner = nullptr;
  std::weak_ptr<bool> owner_alive;

  // However it ends, delivered or given up, the toolbar can act again. From
  // a later task: the last page holding it can go inside any other call.
  ~KioskTransfer() {
    if (owner_alive.expired()) {
      return;
    }
    owner->PostClosure(0, [controller = owner, alive = owner_alive] {
      if (!alive.expired()) {
        controller->RefreshKioskActions();
      }
    });
  }

  // A global quit closes every shell itself (shell rule 40).
  bool SourceIsLive(LinuxShellController& controller) const {
    const auto it = controller.kiosks_.find(source);
    return controller.store_generation_ == store &&
           !controller.host_->IsQuitInProgress() &&
           controller.SpacesEnabled() && controller.tab_backend_ &&
           it != controller.kiosks_.end() &&
           it->second.transfer.lock().get() == this &&
           it->second.phase == Kiosk::Phase::kShown && !it->second.closing &&
           !it->second.incoming && it->second.active_tab == tab;
  }

  // A browser callback may precede the next coalesced window change.
  // Read the original tab again before acting and before asking to close.
  std::optional<TabItem> SourceTab(LinuxShellController& controller) const {
    TabsSnapshot now;
    if (!SourceIsLive(controller) ||
        !controller.tab_backend_->Snapshot(source, &now) ||
        !SourceIsLive(controller)) {
      return std::nullopt;
    }
    const TabItem* item = FindTab(now.items, tab);
    if (!item || !item->active ||
        std::ranges::count(now.items, true, &TabItem::active) != 1) {
      return std::nullopt;
    }
    return *item;
  }

  bool TargetIsLive(LinuxShellController& controller) const {
    if (store != controller.store_generation_ || !controller.SpacesEnabled() ||
        !controller.tab_backend_) {
      return false;
    }
    const Window* window = controller.FindWindow(shell);
    if (shell && (!window || window->closing ||
                  !controller.TakesPartInSpaces(*window))) {
      return false;
    }
    const SpaceModel& model = controller.space_model_;
    if (const auto* agent = model.FindAgentSpace(space)) {
      return shell && agent->host == shell && original &&
             agent->window == original && agent->info.profile_id == profile;
    }
    const auto* target = model.Find(space);
    return target && target->profile_id == profile &&
           (!original || model.InstanceOf(shell, space) == original);
  }

  bool Presented(LinuxShellController& controller, int64_t instance) const {
    if (!instance || !shell || !TargetIsLive(controller)) {
      return false;
    }
    const Window* window = controller.FindWindow(shell);
    const auto browser = controller.browser_profiles_.find(instance);
    if (window->current_space != space || window->presented != instance ||
        browser == controller.browser_profiles_.end() ||
        browser->second.off_the_record != IsIncognitoSpaceId(space) ||
        (!browser->second.off_the_record && browser->second.id != profile)) {
      return false;
    }
    return original
               ? original == instance
               : controller.space_model_.InstanceOf(shell, space) == instance;
  }
};

void LinuxShellController::TransferKioskPage(phi_framework::ShellId shell,
                                             const std::string& space) {
  if (!tab_backend_ || !SpacesEnabled() || gate_parked_ || !CanOpenKiosk()) {
    return;
  }
  // A page takes part in one action at a time. A profile change holds the
  // source until its answer, and the replacement until the source is gone.
  Kiosk* kiosk = KioskOfShell(shell);
  if (!kiosk || kiosk->off_the_record || kiosk->phase != Kiosk::Phase::kShown ||
      kiosk->active_tab <= 0 || KioskIsBusy(*kiosk)) {
    return;
  }
  auto transfer = std::make_shared<KioskTransfer>();
  transfer->store = store_generation_;
  transfer->source = kiosk->browser;
  transfer->tab = kiosk->active_tab;
  transfer->owner = this;
  transfer->owner_alive = transfers_alive_;
  kiosk->transfer = transfer;
  const std::string profile = kiosk->profile;
  // Mac: SpaceManager.swift:6349-6354. Decide from the active Space
  // before SelectSpace changes it.
  const auto key = FocusedNormalShell();
  const auto [targets, active, primary] = KioskSpaces(*kiosk);
  RefreshKioskActions();
  const auto target = std::ranges::find(targets, space, &SpaceInfo::id);
  if (target == targets.end() || !transfer->SourceIsLive(*this)) {
    return;
  }
  const auto* agent = space_model_.FindAgentSpace(space);
  auto destination = agent ? agent->host : key;
  if (!destination && !agent) {
    for (const auto& [id, window] : windows_) {
      if (window->closing || IsIncognito(*window)) {
        continue;
      }
      if (space_model_.InstanceOf(id, space)) {
        destination = id;
        break;
      }
      if (!destination) {
        destination = id;
      }
    }
  }
  transfer->shell = destination;
  transfer->space = space;
  transfer->profile = target->profile_id;
  transfer->original = BrowserForPages(destination, space);
  const auto tab = transfer->SourceTab(*this);
  if (!tab || !transfer->TargetIsLive(*this)) {
    return;
  }
  const auto plan = PlanKioskSpaceTransfer(targets, space, active,
                                           {profile, true, !tab->url.empty()});
  if (!plan) {
    return;
  }
  transfer->action = *plan;
  transfer->url = tab->url;
  WaitingPage page{""};
  page.transfer = transfer;
  if (destination) {
    OpenInSpace(destination, space, std::move(page));
  } else {
    transfer->shell = OpenNormalWindowWithPages(space, {page}, false);
  }
}

// The framework announces a browser or says nothing: a request that failed is
// only in its log (phi_framework_impl.cc, CreateRequestedBrowser), where Mac
// calls onActivationFailed (SpaceManager.swift:11546-11553). As the Windows
// client does for its window requests (phi_profile_service.h:213), the wait
// ends by time. From the announcement on there is no limit.
void LinuxShellController::LimitKioskWait(uint64_t token,
                                          const WaitingPage& page) {
  constexpr int kLimitMs = 20'000;
  if (!page.transfer) {
    return;
  }
  // Nothing but the one transfer and its request: whatever either has become
  // by then, the task cannot reach anything else.
  PostClosure(kLimitMs, [token, waiting = std::weak_ptr(page.transfer)] {
    const auto transfer = waiting.lock();
    if (transfer && !transfer->owner_alive.expired()) {
      transfer->owner->EndKioskWait(token, transfer);
    }
  });
}

void LinuxShellController::EndKioskWait(
    uint64_t token,
    const std::shared_ptr<KioskTransfer>& transfer) {
  const auto request = pending_.find(token);
  if (request == pending_.end()) {
    return;
  }
  auto& pages = request->second.pages;
  const auto page = std::ranges::find(pages, transfer, &WaitingPage::transfer);
  if (page == pages.end()) {
    return;
  }
  std::fprintf(stderr,
               "[PhiClient] a Kiosk's page stays: no window came for Space "
               "%s in time\n",
               transfer->space.c_str());
  pages.erase(page);
  request->second.overdue = true;
}

void LinuxShellController::DeliverKioskPage(const KioskTransfer& transfer,
                                            int64_t instance) {
  const auto presented = [&] { return transfer.Presented(*this, instance); };
  const auto ready = [&] {
    return transfer.SourceIsLive(*this) && presented();
  };
  const auto tab = transfer.SourceTab(*this);
  // A live move takes the page wherever it is now. The other ways open
  // the address that was chosen, so the page must still be at it.
  if (!tab || !presented() ||
      (transfer.action != KioskSpaceTransfer::kMoveLivePage &&
       tab->url != transfer.url)) {
    return;
  }
  if (transfer.action == KioskSpaceTransfer::kMoveLivePage) {
    // The last page going away already closes the Kiosk. The return
    // value alone does not prove that the target owns the moved page.
    TabsSnapshot moved;
    if (tab_backend_->MoveTabToWindow(transfer.source, transfer.tab,
                                      instance) &&
        presented() && tab_backend_->Snapshot(instance, &moved) &&
        presented() && FindTab(moved.items, transfer.tab)) {
      host_->ShowShell(transfer.shell, true);
    }
    return;
  }
  TabsSnapshot before;
  if (!tab_backend_->Snapshot(instance, &before) || !ready()) {
    return;
  }
  // The page answers in a later task (shell rules 17-19). Hand the
  // keyboard to the destination now, so that the Kiosk does not have it
  // when it goes (Mac SpaceManager.swift:6469-6475).
  const auto close_source = [&] {
    OnShellCloseRequested(kiosks_.at(transfer.source).shell);
    if (presented()) {
      host_->ShowShell(transfer.shell, true);
    }
  };
  if (transfer.action == KioskSpaceTransfer::kReopenUrl &&
      (transfer.url.starts_with("https:") ||
       transfer.url.starts_with("http:"))) {
    // Mac: SpaceManager.swift:6437-6468. The one-shot open reports nothing,
    // so the page counts as handed over once it is sent, even if no tab
    // came of it. Only the page that was sent is asked to close.
    tab_backend_->OpenTabBypassingRouting(instance, transfer.url);
    if (presented()) {
      PlaceUserNewTabSince(instance, before.items);
    }
    const auto sent = transfer.SourceTab(*this);
    if (sent && sent->url == transfer.url) {
      close_source();
    }
    return;
  }

  int32_t opened = 0;
  const bool copy = transfer.action == KioskSpaceTransfer::kCopyToProfile;
  if (copy) {
    // Mac: BrowserState.swift:7609-7654. Use the batch's own key and
    // mapping, never the source tab id as a restore key.
    const int32_t anchor = NewTabAnchorIn(instance, before);
    if (!ready()) {
      return;
    }
    const auto ids = tab_backend_->OpenBackgroundTabs(
        instance, {{tab->url, tab->title}}, anchor);
    if (ids.size() == 1) {
      opened = ids.front();
    }
  } else {
    opened = tab_backend_->OpenTab(instance, transfer.url);
  }
  if (opened <= 0 || opened == transfer.tab || FindTab(before.items, opened) ||
      !ready()) {
    return;
  }
  if (copy) {
    TabsSnapshot copied;
    if (!tab_backend_->Snapshot(instance, &copied) || !ready() ||
        !FindTab(copied.items, opened) ||
        !tab_backend_->ActivateTab(instance, opened) || !ready()) {
      return;
    }
  } else {
    PlaceUserNewTab(instance, opened);
  }
  // Mac: SpaceManager.swift:6452-6468. An invalid URL can
  // open a new-tab page instead. A pending load need not have committed.
  const auto source = transfer.SourceTab(*this);
  TabsSnapshot after;
  if (!source || source->url != transfer.url || !ready() ||
      !tab_backend_->Snapshot(instance, &after) || !ready()) {
    return;
  }
  const auto* received = FindTab(after.items, opened);
  if (!received || !received->active ||
      (received->url != transfer.url &&
       received->visible_url != transfer.url)) {
    return;
  }
  close_source();
}

// --- Move to Space -------------------------------------------------------

void LinuxShellController::MoveTabToSpace(phi_framework::ShellId shell,
                                          int32_t tab,
                                          const std::string& target) {
  Window* window = FindWindow(shell);
  if (!window || !SpacesEnabled() || window->presented == 0 || !tab_backend_ ||
      target == SpacesOf(*window).current.id) {
    return;
  }
  const TabItem* item = FindTab(window->state.tabs, tab);
  // An agent Space of this window is a target too (Mac
  // Tab+Sidebar.swift:921-926): its instance is its task's Browser.
  const SpaceModel::AgentSpace* agent = space_model_.FindAgentSpace(target);
  if (agent && agent->host != shell) {
    return;
  }
  const SpaceInfo* to = agent ? &agent->info : space_model_.Find(target);
  const SpaceInfo* from = space_model_.Find(SpacesOf(*window).current.id);
  if (!item || !to || !from) {
    return;
  }
  const int64_t source = window->presented;
  // A live page cannot cross a profile (Mac SpaceManager.swift:6000-6041).
  const bool same_profile = to->profile_id == from->profile_id;
  // None while a change of the Space's profile is replacing the one there.
  const int64_t destination = BrowserForPages(shell, target);
  // Another window that showed the Space keeps its old Browser of it until the
  // change ends, and no new one comes to that window: the tab stays.
  if (profile_change_ &&
      std::ranges::any_of(
          profile_change_->shown_elsewhere,
          [&](const auto& shown) { return shown.second == destination; })) {
    return;
  }
  // Calls the backend, which may call back: `window`, `item`, `to`, `from`
  // and `agent` are not read after it.
  const std::optional<MovedTabs> moved = TabsToMove(*window, *item);
  if (!moved) {
    return;
  }
  // A split with a pane that cannot open again stays, and so does the window
  // (Mac SpaceManager.swift:6616-6620).
  if (!same_profile && moved->tabs.size() > 1 &&
      std::ranges::any_of(moved->pages, [](const PageToOpen& page) {
        return page.url.empty();
      })) {
    return;
  }
  if (destination != 0) {
    // The window goes to the Space only when the tab did go: a refused move
    // leaves everything as it was.
    if (MoveTabsNow(source, *moved, same_profile, destination) != 0) {
      SelectSpace(shell, target);
    }
    return;
  }
  if (profile_change_ && profile_change_->shell == shell &&
      profile_change_->space == target) {
    // The tab waits for the new Browser as a page sent there does: behind the
    // Space's own tabs, in the order sent, and it stays where it is when that
    // Browser does not come. (Mac gives the move up while the new window is
    // being made, SpaceManager.swift:11395-11398.)
    WaitingPage page{""};
    page.tabs_to_move = {shell, target, source, *moved, same_profile};
    OpenInSpace(shell, target, std::move(page));
    return;
  }
  // No Browser there yet: the Space is shown first (it asks for the Browser),
  // the tab follows when the Browser arrives (RunPendingMoves).
  pending_moves_.push_back({shell, target, source, *moved, same_profile});
  SelectSpace(shell, target);
  window = FindWindow(shell);
  if (!window || SpacesOf(*window).current.id != target) {
    pending_moves_.pop_back();  // The Space could not be shown: no move.
  }
}

std::optional<LinuxShellController::MovedTabs> LinuxShellController::TabsToMove(
    const Window& window,
    const TabItem& item) {
  // Copied: the snapshot below may call back.
  const std::vector<TabItem> normal = window.state.tabs;
  const bool was_split = !item.split_id.empty();
  MovedTabs moved;
  moved.pressed = item.id;
  moved.tabs = {item.id};
  moved.pages = {{item.url, item.title}};
  TabsSnapshot now;
  if (!tab_backend_->Snapshot(window.presented, &now)) {
    return was_split ? std::nullopt : std::optional<MovedTabs>(moved);
  }
  const TabSplit* split = FindSplitOfTab(now.splits, moved.pressed);
  if (!split) {
    return moved;
  }
  moved.tabs = split->tabs;
  moved.pages.clear();
  moved.horizontal = split->horizontal;
  const size_t at = static_cast<size_t>(split - now.splits.data());
  if (at < now.split_fractions.size()) {
    moved.fractions = now.split_fractions[at];
  }
  for (const int32_t pane : split->tabs) {
    const TabItem* tab = FindTab(now.items, pane);
    if (!tab || !FindTab(normal, pane)) {
      return std::nullopt;
    }
    moved.pages.push_back({tab->url, tab->title});
  }
  return moved;
}

int32_t LinuxShellController::MoveTabsNow(int64_t source,
                                          const MovedTabs& moved,
                                          bool same_profile,
                                          int64_t destination) {
  const int32_t tab = moved.pressed;
  if (moved.tabs.size() > 1) {
    return same_profile ? MoveSplitNow(source, moved.pressed, destination)
                        : ReopenSplit(source, moved, destination);
  }
  if (same_profile) {
    return tab_backend_->MoveTabToWindow(source, tab, destination) ? tab : 0;
  }
  const std::string& url = moved.pages.front().url;
  const int32_t opened =
      url.empty() ? 0 : tab_backend_->OpenTab(destination, url);
  if (opened != 0) {
    tab_backend_->CloseTab(source, tab);
  }
  return opened;
}

void LinuxShellController::RunMoveThatWaited(const PendingMove& move,
                                             int64_t destination) {
  if (!tab_backend_) {
    return;
  }
  MovedTabs moved = move.moved;
  if (!move.same_profile) {
    // The tab was the user's while it waited: what opens again is the page as
    // it is now, and nothing when it went meanwhile (Mac openCopies reads the
    // tab when the window is there, SpaceManager.swift:6630).
    TabsSnapshot now;
    if (!tab_backend_->Snapshot(move.source, &now)) {
      return;
    }
    moved.pages.clear();
    for (const int32_t id : moved.tabs) {
      const TabItem* tab = FindTab(now.items, id);
      if (!tab || tab->url.empty()) {
        return;
      }
      moved.pages.push_back({tab->url, tab->title});
    }
  }
  MoveTabsNow(move.source, moved, move.same_profile, destination);
}

int32_t LinuxShellController::MoveSplitNow(int64_t source,
                                           int32_t pressed,
                                           int64_t destination) {
  // The strip as it is now: a move that waited for its Browser may find the
  // split changed, or ended, and then the pressed tab moves as a tab (Mac
  // Tab+Sidebar.swift:1053-1057).
  TabsSnapshot now;
  if (!tab_backend_->Snapshot(source, &now)) {
    return 0;
  }
  const TabSplit* split = FindSplitOfTab(now.splits, pressed);
  const int32_t first = split ? split->tabs.front() : pressed;
  // The move of one pane takes the whole split along (Chromium's
  // DetachTabsAndCollectionsForInsertion), but not the group around it, and
  // Chromium does not survive a group that is left empty that way. So the
  // split leaves its group first; Mac's moved split is in no group either
  // (tabs_proxy.cc:3422-3466).
  const TabItem* pane = FindTab(now.items, first);
  if (!pane || (!pane->group_id.empty() &&
                !tab_backend_->RemoveTabFromGroup(source, first))) {
    return 0;
  }
  if (!tab_backend_->MoveTabToWindow(source, first, destination)) {
    return 0;
  }
  // The first pane is the active tab there (Mac tabs_proxy.cc:3436-3453).
  tab_backend_->ActivateTab(destination, first);
  return first;
}

int32_t LinuxShellController::ReopenSplit(int64_t source,
                                          const MovedTabs& moved,
                                          int64_t destination) {
  const std::vector<int32_t> opened = tab_backend_->OpenBackgroundSplit(
      destination, moved.pages, moved.horizontal, moved.fractions);
  // Mac closes the source panes when any page came back; here they stay unless
  // every one did, so that no page is lost; the tabs that did open stay too.
  if (opened.empty() || std::ranges::find(opened, 0) != opened.end()) {
    return 0;
  }
  // The last pane is the active tab there (Mac SpaceManager.swift:6684-6685).
  tab_backend_->ActivateTab(destination, opened.back());
  TabsSnapshot now;
  if (tab_backend_->Snapshot(source, &now)) {
    TabSplit panes;
    panes.tabs = moved.tabs;
    for (const int32_t pane : SplitPanesInCloseOrder(panes, now.items)) {
      tab_backend_->CloseTab(source, pane);
    }
  }
  return opened.back();
}

void LinuxShellController::RunPendingMoves(phi_framework::ShellId shell,
                                           const std::string& space,
                                           int64_t instance) {
  std::vector<PendingMove> due;
  for (auto it = pending_moves_.begin(); it != pending_moves_.end();) {
    if (it->shell == shell && it->space == space) {
      due.push_back(std::move(*it));
      it = pending_moves_.erase(it);
    } else {
      ++it;
    }
  }
  for (const PendingMove& move : due) {
    if (!tab_backend_) {
      return;
    }
    const int32_t shown =
        MoveTabsNow(move.source, move.moved, move.same_profile, instance);
    // A window kept from the last run gets its own tabs back after this call,
    // and one of them becomes the active tab: the moved split is shown again
    // once they are there.
    if (shown != 0 && move.moved.tabs.size() > 1) {
      host_->PostTask(&LinuxShellController::RunActivationTask,
                      new PostedActivation{this, instance, shown}, 0);
    }
  }
}

void LinuxShellController::RunActivationTask(void* context) {
  const std::unique_ptr<PostedActivation> posted(
      static_cast<PostedActivation*>(context));
  LinuxShellController* controller = posted->controller;
  if (controller->tab_backend_) {
    controller->tab_backend_->ActivateTab(posted->instance, posted->tab);
  }
}

}  // namespace phi_client
