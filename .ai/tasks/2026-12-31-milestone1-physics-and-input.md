# Milestone 1: physics and input

- **Status:** in progress
- **Date:** 2026-12-31

## Goal

Everything in milestone 1 of [ROADMAP.md](../../ROADMAP.md), and a sample with a walking character (slopes and steps), a door opened by a trigger, a simple vehicle and a chain of joints, all without PhysX headers.

## Decisions of the user

- Only milestone 1 in this session, then a report.
- Gamepads through XInput, behind an engine interface.
- For milestone 2: scene and asset files are binary only. Mods are not touched for now.

## Parts

Each is one or more commits.

1. [ ] Mesh and convex colliders, several shapes for one body
2. [ ] Force at a point, torque, center of mass, damping, locked axes
3. [ ] Casts and overlaps with any shape, penetration vector
4. [ ] Trigger and contact events
5. [ ] Joints with limits
6. [ ] Mouse wheel, text input, gamepads
7. [ ] Input actions which can be rebound
8. [ ] Fullscreen, VSync which can be turned off
9. [ ] Sample
10. [ ] Docs, roadmap
