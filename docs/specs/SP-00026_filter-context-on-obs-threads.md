---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00026: The filter context stays on the threads of OBS Studio

## Principle

`FilterContext` is the context object of a Background Removal filter: `create` makes it, and
`destroy` deletes it. It, and everything it owns, is never given to a thread that OBS Studio does
not manage. Only the callbacks that libobs calls with it use it, so libobs alone decides when it
lives and when it dies, and no further mechanism is needed to keep it safe.

## Rationale

libobs already orders the callbacks of a source against its destruction. A filter that keeps its
context to those callbacks inherits that order, and its context is destroyed in `destroy`, at a
time when every resource it holds can still be released. A thread of the plugin's own that held
the context would end that guarantee: the context could then be destroyed on that thread, after
libobs has freed the source it borrows, or where the graphics context cannot be entered. Making
that safe needs shared ownership, weak references for the threads, and a queue that releases
graphics resources later, all of it for work that the plugin does not have.

The guarantee rests on these behaviors of libobs, as of OBS Studio 30.2.3 (`vendor/obsproject`):

- `destroy` is called only once the last reference to the source is released:
  `obs_source_release` calls `obs_source_destroy`, which removes the filter from its parent and
  queues `destroy` on the destruction thread of libobs (`libobs/obs-source.c`).
- `video_tick` is called with a reference held: `tick_sources` takes a reference to every source
  with `obs_source_get_ref` before it ticks them, and releases it afterwards
  (`libobs/obs-video.c`).
- `video_render` of the first filter is called with a reference held: the parent takes one with
  `obs_source_get_ref(source->filters.array[0])` before it renders it, and releases it afterwards
  (`libobs/obs-source.c`). A later filter is reached through the filter before it in the same
  render.
- `update` of a source with `OBS_SOURCE_VIDEO` is deferred into its `video_tick`, so it runs
  under the same reference. `create` calls `update` itself, before libobs has the context.
- `destroy` runs on the destruction thread, which holds no lock of libobs, so it can enter the
  graphics context with `obs_enter_graphics`.
- `obs_shutdown` unloads the modules before it frees the graphics subsystem, so the graphics
  context exists while any filter is destroyed and while the module is unloaded.

So no callback runs while `destroy` does, the context is deleted in `destroy` only, and its
destructor can release its graphics resources there.

The plugin used to keep the context in a `std::shared_ptr` that every callback copied, for an
architecture in which threads of the plugin held the context. That architecture is gone, and the
plugin keeps one without such threads.

## Requirements

1. `create` makes the `FilterContext` and gives it to libobs as the data of the source; `destroy`
   deletes it. Nothing else owns it, and no callback copies or extends its ownership.
2. The `FilterContext`, its members and anything they own or borrow are used only inside the
   callbacks that libobs calls with the context. No pointer or reference to them outlives a
   callback.
3. None of them is given to a thread that OBS Studio does not manage: no `std::thread`, no task of
   a thread pool, no Qt object on the UI thread. Work that takes longer than a frame is not a
   reason to move it to such a thread.
4. The destructor of `FilterContext` releases its graphics resources inside the graphics context,
   which it enters itself.

## Known gap

`BackgroundImage`, a member of `FilterContext`, decodes the image on a `std::thread` of its own
(SP-00010), against Requirement 3. Its destructor joins the thread, so the thread never outlives
the context, but the decoding is to move to the threads of OBS Studio when SP-00010 is revised.

## Rejected alternatives

- A `std::shared_ptr` that each callback copies: libobs already keeps the callbacks apart from
  `destroy`, so the copy protects nothing, and a copy kept by anything else would destroy the
  context outside `destroy`.
- A `std::shared_ptr` with `std::weak_ptr` for the plugin's threads: a thread that has locked its
  `std::weak_ptr` when `destroy` runs still releases the last reference itself, so the destructor
  would still have to be safe on any thread.
- A queue of graphics resources that is drained where the graphics context can be entered, as
  `GsUnique` of live-backgroundremoval-lite does: it is needed only when a context can be destroyed
  outside the graphics context, which this principle rules out.
- A global list of the filter contexts: libobs already holds the only owner, as the data of the
  source.

## Verified by

The order of the callbacks is that of libobs, and the rest is checked by reading the code: no
`std::thread`, thread pool or Qt object receives the context or anything it owns.
