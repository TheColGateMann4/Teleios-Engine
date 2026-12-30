# Work only on changed objects

Status: done

**Goal.** Objects that didn't move cost next to nothing in `Scene::Update`. Measured before (Release, 100,000 cubes that stand still, about 30 other objects of which some move): Transforms 2.9 ms, Upload transforms 2.1 ms, Visibility 7.0 ms of a 15 ms frame. The picture must not change.

## Design

### 1. Transforms
- `TransformComponent` gets one flag, `m_changed`, initially **true**. Every setter sets it, and `MarkChanged()` sets it for a new parent. `IsChanged()` reads it. `UpdateWorldTransform(parentMatrix)` rebuilds the local matrix if the flag is set, computes the world matrix and clears the flag. `SetParentTransform`, `UpdateLocalTransformIfNeeded` and `m_accumulatedParentTransform` go away.
- `Scene::SetParent` calls `MarkChanged` on the child (also when detaching).
- `TransformSystem::Update(Registry&, std::vector<Entity>& changed)`: one `ForEach<TransformComponent>` collects entities whose flag is set. Then for each of them, in **reverse** of that order (EnTT iterates newest first, so parents mostly come first): skip it if its flag was cleared meanwhile by an ancestor, otherwise update it with the world matrix of its parent (identity without one) and go down to all of its children, which are always updated. Every updated entity is appended to `changed`; duplicates are allowed. The result is right in any order, since a parent updated later updates its children again.
- `changed` is only appended to. `Scene` keeps it in `m_changedEntities` and clears it after the transforms were collected (section 3), because `FinishInitialization` also updates transforms, without collecting them.

### 2. Bounding boxes that change
`MeshComponent` gets `bool boundingBoxChanged = false`, set by `MeshSystem::UpdateBoundingBox`, which light spheres, camera frustums and new meshes already go through. The scan at the start of `MeshSystem::InitializeNewMeshes` also looks for this flag and appends such entities to the changed list. New meshes are appended after their initialization. A changed box is picked up in the same frame.

### 3. Collecting
`MeshComponent::lastWorldMatrix` goes away: `Scene::m_transforms` holds the same matrix.
`MeshSystem::CollectChanges` (replaces `CollectTransforms`) goes over the changed entities. Entities which are gone, have no mesh, or whose mesh isn't initialized are skipped. If `boundingBoxChanged` is set or the world matrix differs from `transforms[sceneIndex]`:
- write `transforms[sceneIndex]` and `bounds[sceneIndex]` (`BoundingBox`, box plus world position, exactly the calculation of today)
- append the scene index to `changedIndices`, clear `boundingBoxChanged`
- note if the mesh casts a shadow, as now
Duplicates drop out by themselves, since the second time nothing differs. A reused index is always written, because new meshes have `boundingBoxChanged` set. Both vectors are resized to `SceneIndexAllocator::GetCount()` before.

### 4. Transform buffer
New `TransformBuffer` (`Src/Graphics/Bindables/TransformBuffer.{h,cpp}`), root SRV at VS `t0`, still the static resource `"transformBuffer"`. It works like `InstanceBuffer`: one default-heap buffer and one upload buffer for each frame in flight. Move what both share (construction, growing, root parameter binding, address) into a small base class `UploadedBuffer` instead of copying it.
- `Update(graphics, commandList, transforms, changedIndices)`: nothing to do without changed indices. Otherwise sort the indices (the vector may be modified), merge them into ranges, closing gaps of up to 16 elements, copy each range to the same offset in the mapped upload buffer, and record one copy for each range. Transition the resources once around all copies, not once per range.
- If there would be more than 64 ranges, use one range from the first to the last changed index.
- The buffer grows (at least doubling) when `transforms` has more elements than it holds. The content is lost then, so everything is uploaded. An upload buffer can grow later than the main one: each is checked on its own.
- It must have a valid address when nothing was ever written. The address changes only in `Update`, before the draws of the frame.
- `ResizeTransformBufferIfNeeded`, `GetNeededTransformCount`, `m_transformCapacity` and the forced camera change in there go away: they existed because the transforms shared a heap with constant buffers. Check that `BufferHeap` works with no buffer in it; the class `Buffer` stays, unused.

### 5. Visibility
`Scene` keeps seven views: the active camera and the six faces of the shadow light, each `{ cameraIndex, Frustum, std::vector<std::uint8_t> visibility, bool valid }`.
- In `UpdateVisibility`, a view is tested completely if it isn't valid or its frustum differs from the kept one, otherwise only for `changedIndices`. Resize its vector to the index count in both cases. The camera index is always updated, as slots move without the frustum changing. Without a shadow light the six views become invalid.
- Compare the planes by value (`operator==` on `Plane` and `Frustum`, defaulted if possible, no tolerance).
- The complete test loops over the contiguous `bounds`. Unused indices keep an old value and are never read. Avoid copying the box for each test: `HasInside` should take it by const reference.
- `GetVisibility(cameraIndex)` searches the valid views and throws for an unknown index, as now.
- All six shadow views are kept up to date even when shadows aren't redrawn: without changes it costs nothing, and `ShadowPass` can redraw at any time.
- Clear `changedIndices` at the end of the update.

## Second step: culling boxes follow rotation and scale
Requested by the user, done after sections 1 to 5 were checked against the old pictures.
- `BoundingBox::GetTransformed(const DirectX::XMMATRIX&) const`: box around the rotated and scaled box, from its center and half extents (new center = center * matrix, new half extents = half extents times the absolute values of the 3x3 part). An empty box (min above max) stays empty.
- `MeshSystem::CollectChanges` stores `boundingBox.GetTransformed(worldMatrix)` instead of box plus position. Children get the scale of their parents this way too.
- `PrimitiveMesh` sets a cube with the bounding radius as box, which made it safe to rotate. It becomes the real box of the vertices, since rotation would otherwise enlarge it a second time. Remove `GetBoundingRadius` if nothing else uses it.
- Check that nothing else relies on the box being only moved, and that zero thickness (quads) works.

## Second step: uploads lost when a shared buffer grows
`GraphicsBufferSuballocator::Update` replaces the buffer, but queues the copy of the old content with `Pipeline::AddBufferRegionToCopyPipeline`, which runs only in `Renderer::Draw`. Data that `Write` or `Push` records into the new buffer later in the same update is then overwritten by old content.
- Record these copies at once on the graphics command list with `CopyPartiallyTo`. The list is open at every call of `GraphicsBufferAllocatorManager::Update` (`BeginFrame` after `BeginRender`, `FinishInitialization`, `Scene::Update`): verify this.
- Order: the complete old content first, then the moved chunks (`m_selfCopy`), then the pending upload buffers. Today moved chunks come first, so one that moved into a free block gets overwritten.
- Old buffer and upload buffers still go to `FrameResourceDeleter`, after their copies were recorded.
- The copy queue of `Pipeline` has no user afterwards. Leave it.

## Second step: no sorting when much has changed
`TransformBuffer::BuildRanges` sorts only if fewer than an eighth of all transforms changed. Otherwise it takes one range from the lowest to the highest changed index, found in one pass. The limit of 64 ranges stays.

## Not included
The scan for new meshes and the scan for changed flags stay.

## Result
- 100,000 still cubes, Release: CPU 15 -> about 2.5 ms. All 100,000 moving: 19.0 -> 14.6 ms (upload 4.5 -> 3.0), one run each.
- Random test (move, turn, scale, reparent, create, destroy, cameras, lights) against a direct calculation: before the second step 34,329 of 1.6 million checks wrongly culled, afterwards 0 of 1.8 million in Release and 0 in Debug with validation. World matrices always right.
- Rewriting all transforms does not change the picture. Chess scene unchanged. Mass removal, last light removed and new light work.
- Lost uploads: fixed by ordering, the fault itself was never reproduced on screen.
- Open: `m_selfCopy` entries in `GraphicsBufferSuballocator` can go stale if a chunk is resized with its content kept and the buffer does not grow. Nothing does that today (only the unused `Buffer`).
