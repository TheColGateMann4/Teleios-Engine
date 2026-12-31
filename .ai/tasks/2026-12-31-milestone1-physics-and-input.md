# Milestone 1: physics and input

- **Status:** done
- **Date:** 2026-12-31

## Goal

Everything in milestone 1 of [ROADMAP.md](../../ROADMAP.md), and a sample with a walking character (slopes and steps), a door opened by a trigger, a simple vehicle and a chain of joints, all without PhysX headers.

## Decisions of the user

- Only milestone 1 in this session, then a report.
- Gamepads through XInput, behind an engine interface.
- For milestone 2: scene and asset files are binary only. Mods are not touched for now.

## Decisions made without asking

Physics:

- Several shapes for one body are a `PhysicsCompoundShape`, so `description.shape` stays as it is. Hits tell the part.
- Cooked meshes are kept in the shape object, so bodies and worlds share them.
- Every query gives a body at most once. `PhysicsQueryFilter::ignoredBody` leaves out the asking one.
- Events are stored during a step and delivered right after it, so handlers may create and destroy bodies. One handler for each world. Contacts are only reported for bodies which ask for it.
- A body which is destroyed inside a trigger still gives a leave event, with a null pointer and its user data.
- Hinge, slider and ball are D6 joints. A joint whose body or world is gone is detached and harmless.
- The solver of PhysX stays the default one, so simulations don't change. The temporal one, which heavy chains need, is an option of the world.

Input:

- Missed taps and lost mouse movement are fixed as part of the new input state.
- The window is a Unicode window and aware of the DPI, otherwise fullscreen would not have the size of the monitor.
- Fullscreen is borderless. The engine handles Alt+Enter by itself.
- The free camera uses the time of the frame, since its speed would follow the frame rate without VSync.
- Actions are calculated from `Input` when asked, without an update of their own.

Input was done in a second worktree at the same time as physics. It is on `master`, and the worktree is removed.

Sample:

- The course owns its bodies and joints, and the sample moves the entities. So the tests use the same course without a window.
- The character is moved only by casts. Physics doesn't push it, except out of what it overlaps.

## Parts

Each is one or more commits.

1. [x] Mesh and convex colliders, several shapes for one body
2. [x] Force at a point, torque, center of mass, damping, locked axes
3. [x] Casts and overlaps with any shape, penetration vector
4. [x] Trigger and contact events
5. [x] Joints with limits
6. [x] Mouse wheel, text input, gamepads
7. [x] Input actions which can be rebound
8. [x] Fullscreen, VSync which can be turned off
9. [x] Sample
10. [x] Docs, roadmap
