# Physics bodies on child entities

Checked at: 3733cb88 (2027-01-02)
Covers: Src/Scene/Scene.cpp Src/Scene/Systems/PhysicsSystem.cpp Src/Scene/Systems/TransformSystem.cpp Src/Scene/Components/TransformComponent.cpp Src/Scene/Components/PhysicsComponent.h Src/Scene/PhysicsBodyEditing.cpp Src/Scene/ComponentTypes.cpp Src/Scene/SceneFile.cpp Src/Scene/SceneFileContent.cpp Src/Scene/Prefab.cpp Src/Scene/SceneFragment.cpp Src/Scene/Ragdolls.cpp Src/Scene/Systems/NavigationSystem.cpp Src/Scene/Systems/AnimationSystem.cpp Src/Scene/Replication/SceneEntityReplicator.cpp Src/Scene/Replication/SceneEntityReplicatorTrees.cpp Src/Scene/WorldStreaming.cpp Src/Scene/SceneEndpoints.cpp Src/Scene/SceneInspector.cpp Src/Application.cpp Src/HeadlessApplication.cpp Src/Networking (grep only) Editor/Src/EditorCommands.cpp Editor/Src/EditorObjects.cpp Editor/Src/EditorCheck.cpp Editor/Src/EditorWorld.h Editor/Src/EditorGizmoTool.cpp Editor/Src/EditorMarks.cpp Editor/Src/EditorEndpoints.cpp Editor/Src/EditorApplication.cpp Sandbox/Src (grep) Tests/Src (grep and reads)
Uncommitted at the time: none in Teleios-animation (as stated by the request; not verified with git, no shell). Files were read from C:\Projects\worktrees\Teleios-animation, as the request said, since Teleios-joints is being changed.

Path base for every `path:line` below: `C:\Projects\worktrees\Teleios-animation\`

## Answer

1. **Places relying on a body being on a root** are listed under Findings, sections A (refusals) and B (local/world misuse). The main ones: Scene.cpp:598 (AddPhysicsBody refusal), Scene.cpp:134 (SetParent refusal), PhysicsBodyEditing.cpp:829-830 (findAddProblem text), PhysicsSystem.cpp:9-15, 42-96, 98-116 (ApplyPoses, FollowTransforms, Teleport write or read world values as local), ComponentTypes.cpp:107-113 and 232-236 (save and AddBody), SceneFile.cpp:1586-1588 (TurnVelocities only for the first root), Prefab.cpp:39 and SceneFileContent.cpp:62 (one root per prefab), Ragdolls.cpp:912-913 (Teleport of a body entity with a world place), SceneEntityReplicator.cpp:931-937, 944-945, 806-812 (spawn refusal for children, Teleport, local transform sent), NavigationSystem.cpp:113-114, 184, 251, 295 (local values read as world), SceneInspector.cpp:199-208 and 244-249 (position slider, then Teleport), Editor refusals at EditorCommands.cpp:303-304 and EditorObjects.cpp:267-270, Editor check at EditorCheck.cpp:586-594, and EditorObjects.cpp:224-231 (settle skips children).

2. **Effect for a child with a static, kinematic or dynamic body**, one line each (see section C): static, the body is placed at the child's local values as if they were world, and the transform is written with world values, so body and transform disagree by the parent's transform. Kinematic, the same, and SetKinematicTarget receives the local pose. Dynamic, the same misplacement, plus velocities are not turned with a parent's rotation (SceneFile.cpp:1588 only touches the first root). All three: the refusals at Scene.cpp:598, Scene.cpp:134 and PhysicsBodyEditing.cpp:830 would have to be removed, and every reader of a transform as world would have to go through the parent's world matrix.

3. **World transforms of children**:
   - Order per frame (Application::Update, Application.cpp): physics fixed steps run StorePhysicsPoses (Application.cpp:278, Scene.cpp:616-623), fixed systems, OnFixedUpdate, endpoints. After the physics step, ApplyPhysicsPoses (Application.cpp:308, Scene.cpp:625-631) writes the interpolated world pose of each non-static body into its entity's **local** transform (PhysicsSystem.cpp:42-71, SetTransform at :9-15), then Ragdolls::ApplyPoses (Ragdolls.cpp:1067-1092). Then Normal systems (Application.cpp:325), timers and coroutines (:332), OnUpdate (:338), UpdateAnimations (:345; includes AnimationSystem attachments at AnimationSystem.cpp:73-83 and Ragdolls::Advance and Record), Late systems (:352), OnLateUpdate (:358), end-of-frame coroutines (:365), game UI (:369-377), MoveBodiesToEntities only when not simulating (:383-384, PhysicsSystem::FollowTransforms PhysicsSystem.cpp:73-96), then Scene::Update (:386), whose first transform pass is TransformSystem::Update (Scene.cpp:923, TransformSystem.cpp:24-50), then audio (:392) and render.
   - Consequence (inferred from this order): GetWorldTransform and GetWorldPosition return the matrix of the last TransformSystem::Update (TransformComponent.cpp:62-68, 80-83), so Normal and Late systems read the child's world matrix from the previous frame. HeadlessApplication.cpp:37-95 has the same order, with UpdateHeadless (Scene.cpp:1031-1043) as its update.
   - Functions giving the world matrix outside Scene::Update: TransformSystem::CalculateWorldMatrix (TransformSystem.cpp:52-60), which walks the ancestors and builds CalculateLocalTransform at each level (no cache; cost is O(depth) matrix builds and multiplies, plus registry lookups). EditorWorld::Get (Editor/Src/EditorWorld.h:10-18) and EditorCommands.cpp:55-63 GetWorld do the same. The cheap cached alternative is GetWorldTransform, valid only after TransformSystem::Update.
   - Parent scale: CalculateLocalTransform includes scale (TransformComponent.cpp:104-110), and the child world is local times parent world (TransformComponent.cpp:95-102, TransformSystem.cpp:11-21). So a parent's scale scales the child's position, and a non-uniform parent scale with a rotated child produces a shear that a rotation quaternion cannot represent. FitShape uses only the entity's own scale and its own mesh bounds (PhysicsBodyEditing.cpp:554-584), so the shape ignores ancestor scale. ARCHITECTURE.md:747 already says transform scale does not change the collider.

4. **Existing tests expecting the refusal**: yes, three unit tests plus one Sandbox runtime check; see section D. No test calls Scene::AddPhysicsBody on a child or Scene::SetParent on a body entity and expects the throw at Scene level. EcsTests.cpp:186-201 covers only cycles.

5. **Alternatives**:
   - A scene file can hold any number of roots. SceneFile.cpp:640-645 writes every alive entity, and the one-root rule at SceneFileContent.cpp:62 applies only when hasSettings == 0.
   - A prefab can hold exactly one root. Refusals: Prefab.cpp:39 (constructor, THROW_INTERNAL_ERROR_IF "A prefab needs exactly one entity without a parent", GetRootCount() != 1) and SceneFileContent.cpp:62 (CheckContent, called from Importer/ObjectImport.cpp:53 and :58). Write for a prefab walks only the subtree of prefabRoot (SceneFile.cpp:620-636), and Prefab::CreateFromEntity takes one entity (Prefab.cpp:49-56), so Write cannot produce a second root. SceneContent::GetRootCount (SceneFile.cpp:1068-1070) returns the entity count minus child entries (SceneFile.cpp:988).
   - A SceneFragment can hold several roots (SceneFragment.h:26-41, SceneFragment.cpp:265-352). Fragment content is written with hasSettings == 0 (SceneFile.cpp:607 isPart), so the rule at SceneFileContent.cpp:62 would reject a multi-root fragment if CheckContent were run on it. No caller of CheckContent for fragments was found (see Unknown).
   - Grouping without hierarchy: none found. Src/Scene/Components has no tag or group component (Glob of the directory). PrefabComponent only records the source prefab (Prefab.cpp:198-206). The editor's "Group" creates a real parent entity (EditorObjects.cpp:107-114). Replication and stepped loading group by hierarchy roots (SceneEntityReplicatorTrees.cpp:187-210, SceneFile.cpp:1034-1058). WorldStreaming regions hold lists of entities and destroy only roots (WorldStreaming.cpp:597-600).

## Findings

### A. Refusals and messages

- Scene.cpp:598 `THROW_OBJECT_STATE_ERROR_IF("Child entities can't have a physics body", !parent.IsNull())` in AddPhysicsBody. AddPhysicsBody also reads the entity's local position and rotation for the new body (Scene.cpp:601-604).
- Scene.cpp:134 `THROW_OBJECT_STATE_ERROR_IF("Entity with a physics body can't become a child", !parent.IsNull() && Has<PhysicsComponent>(child))` in SetParent. SetParent (Scene.cpp:130-162) only marks the child changed (:154); it does not keep the world pose or move a body.
- PhysicsBodyEditing.cpp:825-833 findAddProblem: "An entity below a parent can't have a physics body" (message at :830). Used as the add refusal (ComponentAccess path, tested at BodyEditingTests.cpp:251-256).
- EditorCommands.cpp:299-312 GetReparentProblem: "{} has a physics body, which only entities without a parent can have" (:304).
- EditorObjects.cpp:259-275 Group: "... which only entities without a parent can have: it can't be grouped" (:269-270).
- EditorCheck.cpp:586-594: the reparent check picks a root without a body ("without a body, which could not get a parent", :586-590).
- SceneEntityReplicator.cpp:929-937: spawn of a replicated prefab entity that is dynamic or has a parent is destroyed and refused (:936 dynamic, :937 "Prefab of a replicated entity can't give it a parent").
- Prefab.cpp:39 and SceneFileContent.cpp:62: see Answer 5.
- SceneFile.cpp:1586 comment "velocities turn with the root, which alone can have a body", and SceneFile.cpp:1588 TurnVelocities(m_scene, m_result.roots.front(), ...).
- SceneFile.cpp:1566-1568 in Builder::Finish: the root is the first entity in m_result.entities whose parent is null. Its SetParent is at :1577-1578, before afterComponents (:1583).
- ComponentTypes.cpp:299-301: AddBody runs through context.Try, so the refusal at Scene.cpp:598 reaches the load as an issue (PrefabTests.cpp:338-339 relies on this).
- SceneFile.cpp:1326-1327 (fragments only) runs AttachToParents (:1339-1373) before the components, so restored children already have their parent when AddBody reads them.

### B. Code reading or writing local transform as world (or the other way)

- PhysicsSystem.cpp:9-15 SetTransform: writes pose.position and pose.rotation (world) into the TransformComponent via SetPosition and SetQuaternionRotation. Used by ApplyPoses (:68-69) and Teleport (:115).
- PhysicsSystem.cpp:42-71 ApplyPoses: interpolates world body poses and writes them into the local transform. Static bodies are skipped (:46-47).
- PhysicsSystem.cpp:73-96 FollowTransforms: reads transform.GetPosition() and GetQuaternionRotation() (local, :78-79), compares with appliedPose (:81), and writes them to the body as world pose (:86), and as kinematic target (:89). It does not check the motion type, so static bodies are affected too (:75 ForEach over all PhysicsComponent).
- PhysicsSystem.cpp:98-116 Teleport: body SetPose(world) (:103), then SetTransform with the body pose (:115). Static bodies are also written to the transform.
- PhysicsBodyEditing.cpp:787-811 Move: writes world position and rotation into the transform (:807, :810); used by ComponentTypes.cpp:149 and PhysicsBodyEditing.cpp:727.
- PhysicsBodyEditing.cpp:695-701 (Apply, before a body is recreated): static bodies take the pose from the local transform (:699-700), moving bodies take GetSavedPose (:696).
- PhysicsBodyEditing.cpp:772-785 GetSavedPose: world body pose, or previousPose if nearly equal.
- ComponentTypes.cpp:107-113 CreateTransformType save: for a non-static body, the saved transform position and rotation are the body pose (world). For a child this saves world values into the local fields, and the load (ComponentTypes.cpp:120-158) would read them back as local.
- ComponentTypes.cpp:120-158 transform apply: with a body calls PhysicsBodyEditing::Move (:148-149), otherwise sets local (:152-156).
- ComponentTypes.cpp:232-236 AddBody: previousPose and appliedPose are set from the local transform. ComponentTypes.cpp:192 reads the local position for a range check only.
- SceneFile.cpp:574-595 TurnVelocities: rotates a dynamic body's velocities by the placement rotation; called only for the first root (:1588).
- SceneFile.cpp:1569-1575 (Builder::Finish): the placement sets the root's local position and rotation (relative to its parent), then components are created (:1583).
- SceneFile.cpp:745-746 shape table: adds shapes of any entity with PhysicsComponent (no root check).
- SceneFragment.cpp:433-443: removes stale PhysicsComponent of restored destroyed entities (no root check).
- Ragdolls.cpp:912-913: if the entity has a PhysicsComponent, PhysicsSystem::Teleport with a world place (hips based). The else branch (:915-930) already converts to local with the parent's world inverse. This is the existing precedent for children.
- Ragdolls.cpp:61-64 GetWorld uses CalculateWorldMatrix. Ragdolls.cpp:681 creates ragdoll bodies with physics.CreateBody directly, not through AddPhysicsBody, and they are not in PhysicsComponent, so they do not hit the refusal.
- Ragdolls.cpp:1067-1092 ApplyPoses: writes joint local transforms from world body poses through the parent model (:418-430), which is the correct conversion.
- AnimationSystem.cpp:73-83: attached entity local = offset times animator model matrix times animator world, times the inverse of the parent's world (CalculateWorldMatrix), then SetLocalMatrix. Precedent for world-to-local.
- Replication, SceneEntityReplicator.cpp:806-812 GetTransform: sends local position, rotation and scale. Replication, SceneEntityReplicator.cpp:752-761 GetViewPosition: uses world position for children (GetWorldPosition), local for roots.
- SceneEntityReplicator.cpp:931-951 spawn: Teleport for a body entity at :944-945 (with the sender's local values), SetScale at :942. Apply at :1181-1201 calls Teleport (:1196) with the received local values. MoveAttachedBody at :1170-1173.
- SceneEntityReplicatorTrees.cpp:319-326 Attach for a root: moves a kept body back into the entity. :340-346: a child keeps its body out of the registry in `replica.body` (unique_ptr) and removes PhysicsComponent (comment "children can't have physics bodies", :340). :350-351 MoveAttachedBody. :354-382 MoveAttachedBody: world matrix via CalculateWorldMatrix (:360), sets body pose (:378) and kinematic target (:381), never writing the transform.
- NavigationSystem.cpp:104-118: obstacle pose for any static or kinematic PhysicsComponent is the local transform (:113-114). NavigationSystem.cpp:178-187: navigation volumes use the local center (:184). NavigationSystem.cpp:225-357: agents use local positions (:251, :295, :323-331). Navigation ignores parents for all of these, whether or not a body exists (existing trap).
- SceneInspector.cpp:199-208 shows and edits the local position; :244-249 calls PhysicsSystem::Teleport with it for a body entity.
- WorldStreaming.cpp:597-600: region unload destroys roots only, so children and their bodies go with them. WorldStreaming.cpp:211-218 and 221-226 refuse to release a child while its parent is in the same region (not body specific).
- SceneEndpoints.cpp:52-64 and 81-117: ConnectPhysics and OnTrigger use PhysicsComponent and userData (set from the entity, Scene.cpp:605) with no root check.
- Editor, EditorCommands.cpp:370-389 EditorReparentCommand: computes the world matrix with GetWorld (:370), calls SetParent (:372), then sets local values so the world is kept (:374-388). It does not call MoveBodiesToEntities, so a later FollowTransforms would read the new local values as world.
- Editor, EditorObjects.cpp:215-232 settle-on-floor: skips children (:224), uses the local position (:228-230), then MoveBodiesToEntities (:231).
- Editor, EditorObjects.cpp:91-114 group middle: world positions with EditorWorld (:96), then local again under the parent (:105).
- Editor, EditorGizmoTool.cpp:30-44 stores local start values plus the parent matrix and world position (:37-41). The gizmo uses world (:58).
- Editor, EditorMarks.cpp:45-61 GetPose uses EditorWorld::Get; the collider is drawn at the entity's world matrix (:352), not at the body pose.
- Editor, EditorApplication.cpp:831-835 draws shapes for any PhysicsComponent (no root check).
- Editor, EditorEndpoints.cpp:83-109 endpoint warnings for bodies: no root check.
- Editor, EditorCheck.cpp:404 height check uses the local y of the box (a root in practice).

### C. What breaks for each motion type, in one line

- Static child: placed at its local values; its transform is written as world by Teleport and FollowTransforms; the save writes world values into local fields.
- Kinematic child: same as static, and SetKinematicTarget receives the local pose (PhysicsSystem.cpp:89, 111; PhysicsBodyEditing.cpp:796). SceneEntityReplicatorTrees.cpp:381 uses the world pose correctly.
- Dynamic child: same misplacement, and its velocities are not rotated with the parent (SceneFile.cpp:1588 touches only the root). FollowTransforms (PhysicsSystem.cpp:81-86) moves the body to the local values whenever they differ from appliedPose, which happens when not simulating, after a reparent, or after an inspector edit.

### D. Existing tests and checks that expect the refusal or the absence of a body

- Tests/Src/BodyEditingTests.cpp:241-258 "An entity below a parent gets no body": :251 (not addable), :252 (Add throws ErrorHandler::Exception), :254-256 (load gives one issue containing "parent"), :257 (no PhysicsComponent).
- Tests/Src/PrefabTests.cpp:305-344 "An instance goes to its place with its velocities": :331-339 instance below a parent has no PhysicsComponent (:338) and exactly one issue (:339).
- Tests/Src/EditorDocumentTests.cpp:252-271 "an entity with a body can't get a parent, which is said": :266 (reparent problem contains "physics body"), :270 (one document issue).
- Tests/Src/ReplicationTests.cpp:1358-1398 "the body of a replica goes with its parent and comes back": :1381 (no PhysicsComponent on a child replica), :1382-1383 and :1387 (physics hits follow the parent's world position), :1392 (body back on detach).
- Sandbox/Src/Networking/NetworkSampleChecksScene.cpp:225-237: runtime check "a child replica has a body" (:231), and the body comes back when detached (:237). Not a unit test.
- No Tests/Src case calls Scene::AddPhysicsBody on a child or Scene::SetParent on an entity with a body and expects the Scene-level throw (Scene.cpp:134, :598). The Scene-level refusals are untested; EcsTests.cpp:186-201 covers cycles only.

### E. Documents which already describe the rule

- ARCHITECTURE.md:747 "Child entities cannot have a body, and transform scale does not change the collider."
- ARCHITECTURE.md:847 "Children can't have physics bodies. While a replica has a parent, its body is taken out of its entity..."
- ARCHITECTURE.md:513 "Below a parent the root gets no physics body, which the issues tell."
- Src/Scene/Prefab.h:25 comment: "Below a parent the root gets no physics body, which the issues tell."

## Inferred

- Bodies are world-space: PhysicsBodyDescription position and rotation are taken from the entity's local values only because the entity is a root (Scene.cpp:603-604). A child body would need the parent's world matrix for creation, for ApplyPoses (local = body world times inverse parent world), for FollowTransforms, and for Teleport. The codebase already has this pattern in AnimationSystem.cpp:73-83 and Ragdolls.cpp:915-930.
- For a child body whose parent is a moving body, the child's transform can only be updated correctly once the parent's world matrix is current. In the frame, the parent's ApplyPoses (Application.cpp:308) runs before TransformSystem::Update (Scene.cpp:923), so the parent's cached world is stale unless CalculateWorldMatrix is used (as Ragdolls does).
- SetParent moves a child without compensating its local values (Scene.cpp:130-162). Callers compensate themselves (EditorCommands.cpp:370-389), so a child's body would need the same compensation, or its pose would change with the reparent.
- XMMatrixDecompose of a world matrix with a non-uniform ancestor scale and a rotated child gives an approximate rotation (shear). Inferred from the matrix composition at TransformComponent.cpp:104-110 and TransformSystem.cpp:52-60; not measured.
- The transform save for a child body (ComponentTypes.cpp:107-113) would produce a file whose local fields hold world values; this follows from the code and has no test.
- Sorting of roots (Scene.cpp:164-187) and the stepped-load trees (SceneFile.cpp:1034-1058) would still hold with child bodies, since they depend only on hierarchy.

## Unknown

- Whether any code path runs CheckContent on a SceneFragment byte stream: the only callers found are Importer/ObjectImport.cpp:53 and :58 and tests. Not traced further.
- Exact PhysicsWorld.h coordinate convention: no comment about it was found in PhysicsWorld.h; world space is inferred (see Inferred).
- Whether Context.Try (SceneLoadContext) catches the Scene.cpp:598 refusal in every load path, including the stepped load. Only the non-stepped path through ComponentTypes.cpp:299-301 was read.
- Whether the Teleios-animation worktree is at 3733cb88 and clean: not checked with git (no shell). The request stated it.
- Whether Teleios-joints has the implementer's in-progress edits to physics and scene file sources: not read, as the request said.
- Navigation volumes for child entities (NavigationSystem.cpp:184) are an existing issue with or without bodies; not investigated further.
