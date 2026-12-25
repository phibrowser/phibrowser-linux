// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_BOOKMARK_ACTIONS_H_
#define CLIENT_BOOKMARK_ACTIONS_H_

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "client/bookmark_store.h"
#include "client/bookmark_tabs.h"
#include "client/pinned_actions.h"
#include "client/tab_backend.h"
#include "client/tab_state.h"

namespace phi_client {

// What the bookmark section does, for one Browser at a time: the store writes
// and the tab calls behind each gesture (Mac BookmarkModel.swift,
// BookmarkModel+Sidebar.swift, BrowserState+Bookmark.swift). A bookmark is
// bound to a tab by the tab's mark like a pinned record (the bind, its gap
// and its icons are PinnedActions'), but the tab is not kept loaded.
class BookmarkActions {
 public:
  using Where = PinnedActions::Where;
  // All three outlive this object; the store may be null (nothing happens).
  BookmarkActions(TabBackend* backend,
                  BookmarkStore* store,
                  PinnedActions* pinned)
      : backend_(backend), store_(store), pinned_(pinned) {}

  // Whether the store can be read at all (an empty tree of one that cannot
  // is no proof of deletions).
  bool Usable() const { return store_ && store_->Usable(); }
  // The Space's whole tree as stored.
  std::vector<BookmarkNode> Nodes(const Where& where) const;
  // The section and the normal list of a Browser whose tabs (the ones the
  // pinned grid left) are `tabs`; `title` is the Space's name. `restored`:
  // this is the first report with tabs of a Browser that session restore or
  // the undo stack rebuilt; a split in it takes back the bookmark it was
  // bound to when the run ended or the window closed (Mac
  // bindRestoredSplitToItsBookmark, BrowserState+Bookmark.swift:579-603). A
  // split that shows up unbound is an ordinary split and its saved binding
  // goes (Mac dropSavedSplitBookmarkBindingIfUnbound, :605-615).
  BookmarkView View(const Where& where,
                    const std::vector<TabItem>& tabs,
                    const std::string& title,
                    bool restored = false);

  // What the Browser's open bookmarks give PinnedActions::SaveFavicons.
  static std::vector<PinnedActions::LiveIcon> LiveIcons(
      const BookmarkView& view);

  // A press on a row: a folder opens or closes; a bookmark switches to its
  // tab, or opens the saved URL, binds it and switches. A split
  // bookmark (Mac openBookmark, BrowserState+Bookmark.
  // swift:245-260) activates the first pane of the split bound to it in this
  // Browser, or opens its pages as a new split (OpenPagesAsSplit) and binds
  // that split to it; a split that did not open whole binds nothing. `tabs`
  // is the Browser's whole list.
  void Click(const Where& where,
             const std::vector<TabItem>& tabs,
             const std::string& guid);
  // The header: opens or closes the section.
  void ToggleRoot(const Where& where);
  // Add to Bookmark / Add to Folder: a bookmark of the tab at the end of
  // `parent` ("" = the top level); the tab itself is not bound. The
  // new guid, "" when nothing was made.
  std::string AddTab(const Where& where,
                     const std::vector<TabItem>& tabs,
                     int32_t tab,
                     const std::string& parent);
  // The same for a page that is not (or not only) a tab: the saved URL and
  // title of a pinned cell that is not open. `favicon` may be null.
  std::string AddPage(const Where& where,
                      const std::string& url,
                      const std::string& title,
                      const std::string& parent,
                      const FaviconBitmap* favicon);
  // Ctrl+D on a page that is no strip tab (a shown Peek; Mac toggleBookmark,
  // SpaceSessionController+Actions.swift:311-316): a bookmark of `url` and
  // `title` at the top level, unless a bookmark of the Space has that url
  // already (as AddActiveTab). No tab is bound. True when one was made.
  bool AddPageOnce(const Where& where,
                   const std::string& url,
                   const std::string& title);
  std::string AddPageToNewFolder(const Where& where,
                                 const std::string& url,
                                 const std::string& title,
                                 const FaviconBitmap* favicon,
                                 const std::string& folder_title);
  // Add Split to Bookmark / Add Split to Folder (Mac addSplitBookmarkFromTab
  // with bindLiveSplit false, BrowserState+Bookmark.swift:128-190): ONE
  // bookmark of `split`'s panes in slot order at the end of `parent` ("" =
  // the top level); the split is not touched or bound. Nothing when a pane
  // has no URL. The new guid, "" when nothing was made.
  std::string AddSplit(const Where& where,
                       const std::vector<TabItem>& tabs,
                       const TabSplit& split,
                       const std::string& parent);
  // New Folder in Add Split to Folder (Mac createFolderAndBookmarkSplit,
  // Tab+Sidebar.swift:643-662): a folder at the top level and the split's
  // bookmark in it. The folder's guid, "" when nothing was made.
  std::string AddSplitToNewFolder(const Where& where,
                                  const std::vector<TabItem>& tabs,
                                  const TabSplit& split,
                                  const std::string& title);
  // Ctrl+D: the active tab's page becomes a bookmark unless the Space
  // has one with that URL. When the active tab is a pane of one of `splits`,
  // the whole split becomes one bookmark at the top level unless the Space
  // has a split bookmark with its first pane's URL (Mac toggleBookmark,
  // SpaceSessionController+Actions.swift:290-306). True when one was made.
  bool AddActiveTab(const Where& where,
                    const std::vector<TabItem>& tabs,
                    const std::vector<TabSplit>& splits = {});
  // A folder named `title` at the end of `parent`; "" when refused. The
  // guid of a folder just made opens it so the new row shows.
  std::string NewFolder(const Where& where,
                        const std::string& parent,
                        const std::string& title);
  // New Folder in Add to Folder: the folder and the tab's bookmark in it.
  std::string AddTabToNewFolder(const Where& where,
                                const std::vector<TabItem>& tabs,
                                int32_t tab,
                                const std::string& title);
  // The inline rename's result: trimmed; an empty name or the
  // same name writes nothing. True when the name was written.
  bool Rename(const Where& where,
              const std::string& guid,
              const std::string& text);
  // The Bookmarks page's address edited in its row (Mac
  // BookmarkManagerViewController.swift:1540-1552, BookmarkModel.swift:
  // 564-613): normalized and stored in the framework's form as by Edit(), the
  // name untouched; the tab bound to the bookmark loads it in place. Nothing
  // for what is no URL, the saved address, a folder or a split bookmark. True
  // when it was written.
  bool SetUrl(const Where& where,
              const std::vector<TabItem>& tabs,
              const std::string& guid,
              const std::string& typed);
  // Delete: the row (a folder with its contents) goes and the
  // pages open for it in this Browser close. True when the store deleted it.
  bool Delete(const Where& where,
              const std::vector<TabItem>& tabs,
              const std::string& guid);
  // Close Tab and the row's minus (Mac closeBookmark, BrowserState+
  // Bookmark.swift:409-424): every pane of the split bound to `guid` in this
  // Browser, else the tab marked with it; nothing when it is not open.
  void Close(const Where& where,
             const std::vector<TabItem>& tabs,
             const std::string& guid);
  // Ctrl+W on `tab` (Mac closeSplitSavedInSidebar, BrowserState+Split.swift:
  // 885-895, from CommandDispatcher.swift:229-239): when `tab` is a pane of
  // a split bound to a bookmark in this Browser, every pane closes and the
  // row reads closed; true then. False leaves the close to the caller.
  bool CloseSplitSavedInSidebar(const Where& where,
                                const std::vector<TabItem>& tabs,
                                int32_t tab);
  // The Browser `browser` is gone: its bindings leave the map (the saved
  // ones stay, Mac BrowserState+Bookmark.swift:559-566).
  void ForgetBrowser(int64_t browser);
  // Whether deleting the row asks first: a folder with something in it.
  bool NeedsConfirmation(const Where& where, const std::string& guid) const;
  // Replace Saved URL with Current.
  void ReplaceSavedUrl(const Where& where,
                       const std::vector<TabItem>& tabs,
                       const std::string& guid);
  // One folder of the editor's folder choice.
  struct FolderEntry {
    std::string guid;
    std::string title;
    int depth = 1;  // 1 at the top level.
    friend bool operator==(const FolderEntry&, const FolderEntry&) = default;
  };
  // The Space's folders, depth first, each level in its stored order (Mac
  // EditPinnedTabView.swift:985-999).
  std::vector<FolderEntry> FolderList(const Where& where) const;
  // The editor's Save (Mac BookmarkModel+Sidebar.swift:500-528): the name
  // and the address (normalized, NormalizeEditedUrl, stored in the
  // framework's form) in one write, then, only when `folder` is not
  // `folder_at_open` (the folder the editor showed selected), a move to the
  // end of `folder` ("" = the top level).
  // The two writes are independent, as Mac's: an address that is no URL
  // writes no name and no address but the move still happens. The tab bound
  // to the bookmark loads the address in place only when it was written and
  // changed (BookmarkModel.swift:597-613). True when everything was written.
  bool Edit(const Where& where,
            const std::vector<TabItem>& tabs,
            const std::string& guid,
            const std::string& title,
            const std::string& url,
            const std::string& folder,
            const std::string& folder_at_open);
  // A row dropped in the section (Mac BookmarkSectionController.swift:172-219,
  // BrowserState.swift:2947-2963): `guid`, a folder with everything inside it,
  // goes into `parent` ("" = the top level), before its child `before` or,
  // when that is "", after its last one. The store is asked once, and only
  // for a move that CheckBookmarkMove finds allowed and that changes the
  // tree. True when the tree changed.
  bool Move(const Where& where,
            const std::string& guid,
            const std::string& parent,
            const std::string& before);
  // A tab row dropped in the section (Mac
  // moveNormalTab(tabId:toBookmark:index:), BrowserState.swift:9137-9163): the
  // tab `tab` of `tabs` becomes a bookmark in `parent` ("" = the top level),
  // before its child `before` or, when that is "", after its last one, and
  // stays open as that bookmark's tab. A page that has a bookmark already gets
  // a second one, as on Mac. The bookmark is made first and the tab marked
  // last; a step the store or the tab strip refuses takes the bookmark back.
  // A tab in a group leaves it right before the mark (:9185-9202) and stays out
  // of it when the mark is refused: the group may be gone with its last tab.
  // Nothing is done for a tab without an address, one that is a record's own
  // already, or a place that is not in the tree. True when the bookmark was
  // made.
  // A pane of one of `splits` stands for its whole split (Mac
  // addSplitBookmarkFromTab, BrowserState+Bookmark.swift:138-207): one split
  // bookmark, as AddSplit makes it, bound to that split, whose panes stay open
  // as its own and get no mark. The binding is the last step and cannot fail.
  // Nothing for a split that is not listed whole, or with a pane that has no
  // address (Mac then saves the first pane alone) or is a record's own.
  bool MoveTabToBookmarks(const Where& where,
                          const std::vector<TabItem>& tabs,
                          int32_t tab,
                          const std::string& parent,
                          const std::string& before,
                          const std::vector<TabSplit>& splits = {});
  // A tab group dropped in the section by its header (Mac
  // convertGroupToBookmarks, BrowserState.swift:9213-9335): a new closed folder
  // `title`, placed as MoveTabToBookmarks places a bookmark, with one bookmark
  // per tab of the group `group` in their order; each tab stays open as its
  // bookmark's and the group is dissolved, right before the first mark. One of
  // `splits` in it is one split bookmark at its first pane's place, bound as by
  // MoveTabToBookmarks (:9252-9265, :9316-9322), after the last mark. A step
  // that is refused takes the folder and the marks back; a group dissolved by
  // then stays so. Nothing is done for no such group, a member without an
  // address (:9266-9272) or a marked one, a split that is not listed whole in
  // the group, or a place that is not in the tree. True when the folder was
  // made.
  bool MoveGroupToBookmarks(const Where& where,
                            const std::vector<TabItem>& tabs,
                            const std::string& group,
                            const std::string& title,
                            const std::string& parent,
                            const std::string& before,
                            const std::vector<TabSplit>& splits = {});
  // A row dropped in the pinned grid (Mac moveBookmarkOut(_:toPinnedTabs:),
  // BrowserState.swift:9503-9568): the bookmark becomes a pinned record of its
  // saved address and title before the unit of the record `before`, or last
  // when that is "", and is deleted; its tab in this Browser stays open as the
  // record's (PinnedActions::PinPage). Any other tab of this Browser marked
  // with it closes, as Delete closes it. Nothing for a folder, one without an
  // address, or one whose tab is a pane of a split or in a tab group. True when
  // it was moved; when a step is refused nothing has changed.
  // A split bookmark (Mac savePinnedSplitFromBookmark, :9920-9971) becomes one
  // pinned split of its saved pages (PinnedActions::PinPages) with the layout
  // of the split bound to it in this Browser, one of `splits`, else the saved
  // one; that split's panes stay open as the records'. Nothing when that split
  // has another number of panes, or is not listed yet right after a press. A
  // pane that left its tab group for this stays out of it when a later step is
  // refused.
  bool MoveToPinned(const Where& where,
                    const std::vector<TabItem>& tabs,
                    const std::string& guid,
                    const std::string& before,
                    const std::vector<TabSplit>& splits = {});
  // A row dropped in the tab list (Mac moveBookmarkOut(_:toNormalTabs:),
  // BrowserState.swift:9575-9626): the bookmark's tab in this Browser stays
  // open as a normal tab before the tab `before`, or last when that is 0, not
  // selected and not reloaded; without one its page opens there in front. Then
  // the bookmark is deleted, and any other tab of this Browser marked with it
  // closes, as Delete closes it. The bookmark goes last, so that a refused step
  // leaves it: its tab gets the mark back (not its place in the strip, which no
  // list shows for a bookmark's tab), a page just opened closes. Nothing for a
  // folder or one without an address. True when it was moved.
  // A split bookmark (Mac openSplitBookmarkAsTabs, :9980-10024): the split
  // bound to it in this Browser goes there whole, bound to nothing any more;
  // without one its pages open as a new split there. Where Mac deletes the
  // bookmark whatever becomes of that split, it stays here when the split does
  // not open (its pages are then normal tabs, as after a press). Nothing right
  // after a press, while `tabs` does not have the split it opened. A split that
  // moved is not moved back when the bookmark could not be deleted.
  bool MoveToTabs(const Where& where,
                  const std::vector<TabItem>& tabs,
                  const std::string& guid,
                  int32_t before);
  // A cell dropped in the section (Mac movePinnedTabOut(pinnedGuid:toBookmark:
  // index:), BrowserState.swift:9343-9399): the pinned record `guid` becomes a
  // bookmark in `parent` before its child `before`, as for MoveTabToBookmarks,
  // with the address the cell stands for (its open page's in this Browser, else
  // the saved one), the saved title and the page's icon, else the record's
  // saved one, never a custom icon; its tab stays open as that bookmark's, no
  // longer kept loaded. The record goes last, so that a refused step leaves it:
  // the bookmark is taken back and the tab gets its mark back. Nothing for a
  // record whose tab is a pane of a split or in a tab group, one without an
  // address, or a place that is not in the tree. True when it was moved.
  // A pane of a pinned split stands for the whole split (Mac
  // savePinnedSplitAsBookmark, :9410-9496): one split bookmark of its pages
  // (PinnedActions::SplitPagesOf, which says when nothing is done), and its
  // records go. With every pane open in this Browser they stay open as that
  // bookmark's split, one of `splits` or, when they are in none, made first;
  // with only some open the bookmark is closed and those are normal tabs. When
  // a later step is refused, a split just made stays.
  bool MovePinToBookmarks(const Where& where,
                          const std::vector<TabItem>& tabs,
                          const std::string& guid,
                          const std::string& parent,
                          const std::string& before,
                          const std::vector<TabSplit>& splits = {});
  // The editor's Save from its "New Folder..." page (Mac EditPinnedTabView.
  // swift:932-941, BookmarkModel+Sidebar.swift:490-496): a folder named
  // `folder_name` (trimmed) at the top level of this Space, then Edit() with
  // it as the choice. Nothing is written when the bookmark is gone, the name
  // is blank or the store refuses the folder (one line, no name).
  bool EditIntoNewFolder(const Where& where,
                         const std::vector<TabItem>& tabs,
                         const std::string& guid,
                         const std::string& title,
                         const std::string& url,
                         const std::string& folder_name,
                         const std::string& folder_at_open);
  // Where a write the store refused is told (one line, no title or URL).
  void SetProblemSink(std::function<void(const std::string&)> sink) {
    problem_ = std::move(sink);
  }
  // Open in New Tab: the saved URL in a tab bound to nothing.
  void OpenInNewTab(const Where& where, const std::string& guid);
  // A split bookmark's Open in New Tab (Mac openSplitInNewTab, BookmarkModel+
  // Sidebar.swift:339-346): its saved pages, two to four, as a new split in
  // the saved layout that is bound to nothing; a split already bound to the
  // bookmark stays bound and untouched.
  void OpenSplitInNewTab(const Where& where, const std::string& guid);
  // A split bookmark's convert item (Mac convertSplitLayout and
  // updateBookmarkSplitLayout, BookmarkModel+Sidebar.swift:350-357,
  // BrowserState+Bookmark.swift:296-302): the other layout is stored (panes
  // and names stay) and the split bound to the bookmark in this Browser, if
  // `tabs` has it, takes it. Nothing is changed when the store refuses.
  void ConvertSplitLayout(const Where& where,
                          const std::vector<TabItem>& tabs,
                          const std::string& guid);
  // As Mac compares the page's text with the saved one
  // (BookmarkModel+Sidebar.swift:130-154).
  static bool CanReplaceSavedUrl(const BookmarkRow& row);
  // The bookmark guids of the Space: marks naming one are not orphans.
  std::set<std::string> Bookmarks(const Where& where) const;
  // Bookmark guid -> split id, of one Browser.
  using Bindings = std::map<std::string, std::string>;
  Bindings SplitsOf(int64_t instance) const;

 private:
  // Whether the live `split` can become a bookmark's: every pane is listed and
  // has an address, and neither a pane nor the split is a record's own.
  bool CanTakeSplit(const Where& where,
                    const std::vector<TabItem>& tabs,
                    const TabSplit& split) const;
  // Makes the live split `split` the open state of the split bookmark `guid`
  // in this Browser, and saves that for the next start.
  void BindSplit(const Where& where,
                 const std::vector<TabItem>& tabs,
                 const std::string& guid,
                 const std::string& split);
  // Whether `parent` is a folder of the Space's tree, or "" for the top level,
  // and `before` a child of it, or "" for after its last one.
  bool HasPlace(const Where& where,
                const std::string& parent,
                const std::string& before) const;
  // What was dropped at a place HasPlace() found becomes a bookmark, or a
  // folder of them: `add` makes it at the end of `parent` ("" when refused), it
  // goes before `before`, and `take` gives it the page or pages it was made of.
  // A refused step deletes it again and is told to the problem sink with
  // `stays`, what is left then.
  bool MakeAt(const Where& where,
              const std::string& parent,
              const std::string& before,
              const std::function<std::string()>& add,
              const std::function<bool(const std::string& guid)>& take,
              const char* stays);
  // A split bound to a bookmark in one Browser (Mac splitBookmarkBindings,
  // one map per window, BrowserState.swift:568). Kept for the run only.
  struct BoundSplit {
    std::string split;
    // A report has shown the split: once it is gone from one, the binding
    // ends (Mac handleSplitRemoved, BrowserState+Split.swift:794-829). Until
    // then a report that has not caught up with the new split keeps it.
    bool seen = false;
  };
  // The split bound to `guid` in `where`'s Browser, if `tabs` has it; null
  // otherwise.
  const BoundSplit* LiveSplit(const Where& where,
                              const std::vector<TabItem>& tabs,
                              const std::string& guid) const;

  // Whether a split is bound to `guid` that `tabs` does not have: a press has
  // just opened it.
  bool AwaitsSplit(const Where& where,
                   const std::vector<TabItem>& tabs,
                   const std::string& guid) const;
  // Ends the binding of `guid`, to a split `tabs` has, then `then`; when that
  // is refused the binding is as before. What `then` said.
  bool WithoutBinding(const Where& where,
                      const std::vector<TabItem>& tabs,
                      const std::string& guid,
                      const std::function<bool()>& then);
  // MovePinToBookmarks of a pane of a pinned split.
  bool MovePinnedSplitToBookmarks(const Where& where,
                                  const std::vector<TabItem>& tabs,
                                  const std::string& guid,
                                  const std::string& parent,
                                  const std::string& before,
                                  const std::vector<TabSplit>& splits);
  // The icon a bookmark of the pinned `page` gets: the open page's, read into
  // `live`, else the record's saved one, null for none.
  const FaviconBitmap* IconFor(const Where& where,
                               const PinnedActions::Page& page,
                               FaviconBitmap* live) const;
  // MoveToTabs and MoveToPinned of the split bookmark `node`.
  bool MoveSplitToTabs(const Where& where,
                       const std::vector<TabItem>& tabs,
                       const BookmarkNode& node,
                       int32_t before);
  bool MoveSplitToPinned(const Where& where,
                         const std::vector<TabItem>& tabs,
                         const BookmarkNode& node,
                         const std::string& before,
                         const std::vector<TabSplit>& splits);

  // Whether `where`'s bindings are saved with the account: not in an
  // Incognito Space (Mac !isIncognito, BrowserState+Bookmark.swift:543),
  // not without a usable store.
  bool Saves(const Where& where) const;
  // Mac takeSplitBookmarkBindingsFromPreviousRunIfNeeded (BrowserState+
  // Bookmark.swift:540-551): the first time, what the previous run saved
  // moves into previous_ and the account's copy is emptied.
  void TakePreviousRun();
  // Mac saveSplitBookmarkBindings(since:) (BrowserState+Bookmark.swift:
  // 553-577): `old` is where.instance's bindings before a change, `tabs` the
  // Browser's tabs (a split among them is still up).
  void Save(const Where& where,
            const Bindings& old,
            const std::vector<TabItem>& tabs);

  // Mac bindRestoredSplitToItsBookmark for each split of `tabs` when
  // `restored`, then dropSavedSplitBookmarkBindingIfUnbound for each split
  // of `tabs` (BrowserState+Bookmark.swift:579-615).
  void SettleArrivals(const Where& where,
                      const std::vector<TabItem>& tabs,
                      bool restored);

  TabBackend* const backend_;
  BookmarkStore* const store_;
  PinnedActions* const pinned_;
  std::function<void(const std::string&)> problem_;
  // Per Browser: bookmark guid -> its bound split.
  std::map<int64_t, std::map<std::string, BoundSplit>> bound_;
  // What the previous run saved (split id -> guid), taken out at first use
  // and kept for this run only (Mac splitBookmarkBindingsFromPreviousRun,
  // BrowserState+Bookmark.swift:526-529): a parked Space's split takes its
  // bookmark from here when its Browser is rebuilt.
  bool previous_taken_ = false;
  std::map<std::string, std::string> previous_;
};

}  // namespace phi_client

#endif  // CLIENT_BOOKMARK_ACTIONS_H_
