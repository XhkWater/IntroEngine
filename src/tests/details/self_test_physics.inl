// Physics components (Collider / Rigidbody), FixedUpdate and the rigid body
// script API. Included from preview.cpp after self_test_scripting.inl.
    {
        const auto nearlyValue = [](float a, float b) { return std::fabs(a - b) < 1.0e-3f; };
        // ---- Collider / Rigidbody component model and serialization ------
        SceneDocument physicsDoc;
        const int pc = physicsDoc.RootCollection();
        const int boxId = physicsDoc.AddEmptyObject(pc);
        SceneObject* boxObject = physicsDoc.FindObject(boxId);
        std::string componentError;
        const bool addedCollider = physicsDoc.AddComponent(boxId, SceneComponentType::Collider, componentError);
        const bool addedBody = physicsDoc.AddComponent(boxId, SceneComponentType::Rigidbody, componentError);
        const bool duplicateCollider = physicsDoc.AddComponent(boxId, SceneComponentType::Collider, componentError);
        check(addedCollider && addedBody && duplicateCollider && boxObject->collider.has_value() &&
                  boxObject->ColliderCount() == 2 && boxObject->extraColliders.size() == 1 &&
                  boxObject->rigidbody.has_value() &&
                  physicsDoc.HasComponent(boxId, SceneComponentType::Collider) &&
                  physicsDoc.HasComponent(boxId, SceneComponentType::Rigidbody),
              "Collider can be added more than once per object while Rigidbody stays single-instance");
        boxObject = physicsDoc.FindObject(boxId);
        check(boxObject->rigidbody.has_value() && !boxObject->rigidbody->interpolate,
              "Rigidbody 自动补帧 (interpolate) defaults to off");
        boxObject->collider->shape = SceneColliderShape::Box;
        boxObject->collider->isTrigger = true;
        boxObject->collider->friction = 0.35f;
        boxObject->collider->bounciness = 0.6f;
        boxObject->collider->boxPosition = {1.0f, 2.0f, 3.0f};
        boxObject->collider->boxRotation = {10.0f, 20.0f, 30.0f};
        boxObject->collider->boxScale = {1.5f, 2.5f, 3.5f};
        boxObject->rigidbody->mass = 4.0f;
        boxObject->rigidbody->drag = 0.25f;
        boxObject->rigidbody->angularDrag = 0.5f;
        boxObject->rigidbody->useGravity = false;
        boxObject->rigidbody->interpolate = true;
        const std::filesystem::path physicsScenePath = outputDir / L"physics-components.iscene";
        const bool physicsSaved = physicsDoc.SaveToFile(physicsScenePath);
        SceneDocument physicsDocLoaded;
        const bool physicsLoaded = physicsDocLoaded.LoadFromFile(physicsScenePath);
        const SceneObject* loadedBox = physicsDocLoaded.FindObject(boxId);
        check(physicsSaved && physicsLoaded && loadedBox != nullptr && loadedBox->collider.has_value() &&
                  loadedBox->rigidbody.has_value() &&
                  loadedBox->collider->shape == SceneColliderShape::Box &&
                  loadedBox->collider->isTrigger && nearlyValue(loadedBox->collider->friction, 0.35f) &&
                  nearlyValue(loadedBox->collider->bounciness, 0.6f) &&
                  nearlyValue(loadedBox->collider->boxPosition.x, 1.0f) &&
                  nearlyValue(loadedBox->collider->boxPosition.y, 2.0f) &&
                  nearlyValue(loadedBox->collider->boxPosition.z, 3.0f) &&
                  nearlyValue(loadedBox->collider->boxRotation.x, 10.0f) &&
                  nearlyValue(loadedBox->collider->boxRotation.y, 20.0f) &&
                  nearlyValue(loadedBox->collider->boxRotation.z, 30.0f) &&
                  nearlyValue(loadedBox->collider->boxScale.x, 1.5f) &&
                  nearlyValue(loadedBox->collider->boxScale.y, 2.5f) &&
                  nearlyValue(loadedBox->collider->boxScale.z, 3.5f) &&
                  nearlyValue(loadedBox->rigidbody->mass, 4.0f) &&
                  nearlyValue(loadedBox->rigidbody->drag, 0.25f) &&
                  nearlyValue(loadedBox->rigidbody->angularDrag, 0.5f) &&
                  !loadedBox->rigidbody->useGravity && loadedBox->rigidbody->interpolate,
              "Collider and Rigidbody fields (including 自动补帧) survive a scene save/load round trip");
        {
            SceneObject* capsuleObject = physicsDoc.FindObject(boxId);
            capsuleObject->collider->shape = SceneColliderShape::Capsule;
            capsuleObject->collider->capsuleRadius = 0.75f;
            capsuleObject->collider->capsuleHeight = 2.5f;
            capsuleObject->collider->capsuleDirection = SceneCapsuleDirection::X;
            capsuleObject->collider->capsulePosition = {0.1f, 0.2f, 0.3f};
            const std::filesystem::path capsulePath = outputDir / L"physics-capsule.iscene";
            const bool capsuleSaved = physicsDoc.SaveToFile(capsulePath);
            SceneDocument capsuleLoaded;
            const bool capsuleRead = capsuleLoaded.LoadFromFile(capsulePath);
            const SceneObject* capsule = capsuleLoaded.FindObject(boxId);
            check(capsuleSaved && capsuleRead && capsule && capsule->collider.has_value() &&
                      capsule->collider->shape == SceneColliderShape::Capsule &&
                      nearlyValue(capsule->collider->capsuleRadius, 0.75f) &&
                      nearlyValue(capsule->collider->capsuleHeight, 2.5f) &&
                      capsule->collider->capsuleDirection == SceneCapsuleDirection::X &&
                      nearlyValue(capsule->collider->capsulePosition.y, 0.2f),
                  "Capsule collider shape, size and direction survive save/load");
            std::string removeError;
            const bool removedBody = physicsDoc.RemoveComponent(boxId, SceneComponentType::Rigidbody, removeError);
            const bool removedCollider = physicsDoc.RemoveComponent(boxId, SceneComponentType::Collider, removeError);
            const bool removedLastCollider =
                physicsDoc.RemoveComponent(boxId, SceneComponentType::Collider, removeError);
            check(removedBody && removedCollider && removedLastCollider &&
                      !physicsDoc.FindObject(boxId)->rigidbody.has_value() &&
                      !physicsDoc.FindObject(boxId)->collider.has_value() &&
                      physicsDoc.FindObject(boxId)->components.size() == 1,
                  "Collider and Rigidbody components can be removed again");
        }

        // ---- Multiple Colliders on one object form a compound body -------
        {
            SceneDocument compound;
            const int root = compound.RootCollection();
            const int bodyId = compound.AddCubeObject(root);
            compound.FindObject(bodyId)->name = "Compound";
            (void)compound.AddComponent(bodyId, SceneComponentType::Collider, componentError);
            (void)compound.AddComponent(bodyId, SceneComponentType::Collider, componentError);
            (void)compound.AddComponent(bodyId, SceneComponentType::Rigidbody, componentError);
            SceneObject* body = compound.FindObject(bodyId);
            body->collider->shape = SceneColliderShape::Box;
            body->collider->boxScale = {1.0f, 1.0f, 1.0f};
            // The primary shape is far outside the ground; only the second
            // Collider overlaps it and can keep the body from falling.
            body->collider->boxPosition = {50.0f, 0.0f, 0.0f};
            body->extraColliders[0].shape = SceneColliderShape::Box;
            body->extraColliders[0].boxScale = {1.0f, 1.0f, 1.0f};
            body->extraColliders[0].boxPosition = {0.0f, 0.0f, 0.0f};
            body->extraColliders[0].friction = 0.4f;
            body->extraColliders[0].isTrigger = false;
            body->transform.position = {0.0f, 0.0f, 2.0f};
            const int groundId = compound.AddCubeObject(root);
            compound.FindObject(groundId)->name = "Ground";
            compound.FindObject(groundId)->transform.position = {0.0f, 0.0f, -0.5f};
            compound.FindObject(groundId)->transform.scale = {40.0f, 40.0f, 1.0f};
            compound.FindObject(groundId)->collider = MakeDefaultSceneCollider();
            compound.FindObject(groundId)->components.push_back(SceneComponentType::Collider);
            const std::filesystem::path compoundPath =
                outputDir / L"physics-compound.iscene";
            const bool compoundSaved = compound.SaveToFile(compoundPath);
            SceneDocument compoundLoaded;
            const bool compoundRead = compoundLoaded.LoadFromFile(compoundPath);
            const SceneObject* loadedCompound = compoundLoaded.FindObject(bodyId);
            const bool compoundRoundTrip =
                compoundSaved && compoundRead && loadedCompound != nullptr &&
                loadedCompound->ColliderCount() == 2 &&
                loadedCompound->extraColliders.size() == 1 &&
                loadedCompound->extraColliders[0].shape == SceneColliderShape::Box &&
                nearlyValue(loadedCompound->extraColliders[0].friction, 0.4f) &&
                loadedCompound->components.size() ==
                    std::count(loadedCompound->components.begin(),
                               loadedCompound->components.end(),
                               SceneComponentType::Collider) + 4;
            physics::PhysicsWorld compoundWorld;
            compoundWorld.Initialize(compound);
            int compoundEnters = 0;
            for (int step = 0; step < 240; ++step) {
                compoundWorld.Step(compound, 1.0f / 60.0f);
                for (const physics::PhysicsWorld::Event& event : compoundWorld.TakeEvents()) {
                    if (event.type == physics::PhysicsWorld::CollisionEnter &&
                        ((event.colliderA == bodyId && event.colliderB == groundId) ||
                         (event.colliderA == groundId && event.colliderB == bodyId))) {
                        ++compoundEnters;
                    }
                }
            }
            const SceneObject* settled = compound.FindObject(bodyId);
            check(compoundRoundTrip && settled != nullptr &&
                      settled->transform.position.z > -0.2f && compoundEnters >= 1,
                  "serialized extra Colliders act as compound physics shapes and keep the body above the ground");

            // Put both shapes at the same spot: every contact frame must
            // still deliver at most one CollisionEnter for the owner pair.
            SceneDocument overlapping = compound;
            overlapping.FindObject(bodyId)->collider->boxPosition = {};
            overlapping.FindObject(bodyId)->transform.position = {0.0f, 0.0f, 2.0f};
            physics::PhysicsWorld overlapWorld;
            overlapWorld.Initialize(overlapping);
            int duplicateEnterFrames = 0;
            for (int step = 0; step < 90; ++step) {
                overlapWorld.Step(overlapping, 1.0f / 60.0f);
                int entersThisFrame = 0;
                for (const physics::PhysicsWorld::Event& event : overlapWorld.TakeEvents()) {
                    if (event.type == physics::PhysicsWorld::CollisionEnter &&
                        event.colliderA == bodyId && event.colliderB == groundId) {
                        ++entersThisFrame;
                    }
                }
                if (entersThisFrame > 1) {
                    ++duplicateEnterFrames;
                }
            }
            check(duplicateEnterFrames == 0,
                  "two overlapping Colliders on one object emit at most one CollisionEnter per owner pair");
        }

        // ---- Direct physics world checks ----------------------------------
        const auto addPhysicsBox = [](SceneDocument& d, int collection, int parent, const Vec3& position,
                                      const Vec3& size, bool rigidbody) {
            const int id = d.AddEmptyObject(collection);
            if (parent >= 0) {
                SceneObject* object = d.FindObject(id);
                object->parentObjectId = parent;
                object->collectionId = d.FindObject(parent)->collectionId;
            }
            SceneObject* object = d.FindObject(id);
            object->transform.position = position;
            std::string error;
            d.AddComponent(id, SceneComponentType::Collider, error);
            object = d.FindObject(id);
            object->collider->shape = SceneColliderShape::Box;
            object->collider->boxScale = size;
            if (rigidbody) {
                d.AddComponent(id, SceneComponentType::Rigidbody, error);
            }
            return id;
        };
        {
            // Box falls onto a static ground box and comes to rest on top.
            SceneDocument fallDoc;
            const int ground = addPhysicsBox(fallDoc, fallDoc.RootCollection(), -1, {0.0f, 0.0f, -0.5f},
                                             {20.0f, 20.0f, 1.0f}, false);
            const int cube = addPhysicsBox(fallDoc, fallDoc.RootCollection(), -1, {0.0f, 0.0f, 3.0f},
                                           {1.0f, 1.0f, 1.0f}, true);
            (void)ground;
            physics::PhysicsWorld world;
            world.Initialize(fallDoc);
            for (int i = 0; i < 80; ++i) {
                world.Step(fallDoc, 0.05f);
            }
            const SceneObject* settled = fallDoc.FindObject(cube);
            const Vec3 v = world.GetVelocity(cube);
            check(settled != nullptr && settled->transform.position.z > 0.45f &&
                      settled->transform.position.z < 0.56f &&
                      std::fabs(settled->transform.position.x) < 0.05f &&
                      std::fabs(settled->transform.position.y) < 0.05f && std::fabs(v.z) < 0.25f,
                  "a Rigidbody box falls under gravity, is stopped by a static Collider box and rests on top");
        }
        {
            // Own collider is a trigger; the solid collider on the child is
            // what the Rigidbody collides with.
            SceneDocument childDoc;
            addPhysicsBox(childDoc, childDoc.RootCollection(), -1, {0.0f, 0.0f, -0.5f},
                          {20.0f, 20.0f, 1.0f}, false);
            const int body = childDoc.AddEmptyObject(childDoc.RootCollection());
            SceneObject* bodyObject = childDoc.FindObject(body);
            bodyObject->transform.position = {0.0f, 0.0f, 3.0f};
            std::string error;
            childDoc.AddComponent(body, SceneComponentType::Collider, error);
            bodyObject = childDoc.FindObject(body);
            bodyObject->collider->isTrigger = true;
            childDoc.AddComponent(body, SceneComponentType::Rigidbody, error);
            const int foot = childDoc.AddEmptyObject(childDoc.RootCollection());
            SceneObject* footObject = childDoc.FindObject(foot);
            footObject->parentObjectId = body;
            footObject->transform.position = {0.0f, 0.0f, -0.5f};
            childDoc.AddComponent(foot, SceneComponentType::Collider, error);
            footObject = childDoc.FindObject(foot);
            footObject->collider->shape = SceneColliderShape::Box;
            footObject->collider->boxScale = {0.8f, 0.8f, 1.0f};
            physics::PhysicsWorld world;
            world.Initialize(childDoc);
            for (int i = 0; i < 80; ++i) {
                world.Step(childDoc, 0.05f);
            }
            const SceneObject* settled = childDoc.FindObject(body);
            check(settled != nullptr && settled->transform.position.z > 0.9f &&
                      settled->transform.position.z < 1.06f,
                  "a Rigidbody collides through its child's non-trigger Collider while its own Collider is a trigger");
        }
        {
            // Capsule lying along X lands on its side: centre height = radius.
            SceneDocument capsuleDoc;
            addPhysicsBox(capsuleDoc, capsuleDoc.RootCollection(), -1, {0.0f, 0.0f, -0.5f},
                          {20.0f, 20.0f, 1.0f}, false);
            const int capsuleId = capsuleDoc.AddEmptyObject(capsuleDoc.RootCollection());
            SceneObject* capsule = capsuleDoc.FindObject(capsuleId);
            capsule->transform.position = {0.0f, 0.0f, 3.0f};
            std::string error;
            capsuleDoc.AddComponent(capsuleId, SceneComponentType::Collider, error);
            capsule = capsuleDoc.FindObject(capsuleId);
            capsule->collider->shape = SceneColliderShape::Capsule;
            capsule->collider->capsuleRadius = 0.5f;
            capsule->collider->capsuleHeight = 2.0f;
            capsule->collider->capsuleDirection = SceneCapsuleDirection::X;
            capsuleDoc.AddComponent(capsuleId, SceneComponentType::Rigidbody, error);
            physics::PhysicsWorld world;
            world.Initialize(capsuleDoc);
            for (int i = 0; i < 80; ++i) {
                world.Step(capsuleDoc, 0.05f);
            }
            const SceneObject* settled = capsuleDoc.FindObject(capsuleId);
            check(settled != nullptr && settled->transform.position.z > 0.44f &&
                      settled->transform.position.z < 0.58f,
                  "a Capsule Collider with a Rigidbody lands on a static box and rests at its radius height");
        }
        {
            // Trigger events: enter and exit while the body falls through.
            SceneDocument triggerDoc;
            addPhysicsBox(triggerDoc, triggerDoc.RootCollection(), -1, {0.0f, 0.0f, -0.5f},
                          {20.0f, 20.0f, 1.0f}, false);
            const int triggerId = triggerDoc.AddEmptyObject(triggerDoc.RootCollection());
            SceneObject* trigger = triggerDoc.FindObject(triggerId);
            trigger->transform.position = {0.0f, 0.0f, 2.0f};
            std::string error;
            triggerDoc.AddComponent(triggerId, SceneComponentType::Collider, error);
            trigger = triggerDoc.FindObject(triggerId);
            trigger->collider->shape = SceneColliderShape::Box;
            trigger->collider->isTrigger = true;
            trigger->collider->boxScale = {3.0f, 3.0f, 1.0f};
            const int faller = addPhysicsBox(triggerDoc, triggerDoc.RootCollection(), -1,
                                             {0.0f, 0.0f, 4.0f}, {1.0f, 1.0f, 1.0f}, true);
            physics::PhysicsWorld world;
            world.Initialize(triggerDoc);
            int enters = 0, exits = 0, stays = 0;
            float lowest = 4.0f;
            for (int i = 0; i < 80; ++i) {
                world.Step(triggerDoc, 0.05f);
                lowest = std::min(lowest, triggerDoc.FindObject(faller)->transform.position.z);
                for (const physics::PhysicsWorld::Event& event : world.TakeEvents()) {
                    if (event.type == physics::PhysicsWorld::TriggerEnter) ++enters;
                    if (event.type == physics::PhysicsWorld::TriggerExit) ++exits;
                    if (event.type == physics::PhysicsWorld::TriggerStay) ++stays;
                }
            }
            check(enters == 1 && exits == 1 && stays >= 1 && lowest < 2.0f,
                  "a trigger Collider reports TriggerEnter / Stay / Exit and does not block the Rigidbody");
            check(triggerDoc.FindObject(triggerId)->transform.position.z == 2.0f,
                  "trigger overlap does not move the static trigger object");
        }
        {
            // Restitution: a bouncy box rebounds from a bouncy ground.
            SceneDocument bounceDoc;
            const int ground = addPhysicsBox(bounceDoc, bounceDoc.RootCollection(), -1,
                                             {0.0f, 0.0f, -0.5f}, {20.0f, 20.0f, 1.0f}, false);
            bounceDoc.FindObject(ground)->collider->bounciness = 1.0f;
            const int ball = addPhysicsBox(bounceDoc, bounceDoc.RootCollection(), -1,
                                           {0.0f, 0.0f, 5.0f}, {1.0f, 1.0f, 1.0f}, true);
            bounceDoc.FindObject(ball)->collider->bounciness = 1.0f;
            physics::PhysicsWorld world;
            world.Initialize(bounceDoc);
            bool bounced = false;
            float peakAfterBounce = 0.0f;
            float previous = 5.0f;
            for (int i = 0; i < 80; ++i) {
                world.Step(bounceDoc, 0.02f);
                const float z = bounceDoc.FindObject(ball)->transform.position.z;
                if (z > previous + 0.02f) bounced = true;
                if (bounced) peakAfterBounce = std::max(peakAfterBounce, z);
                previous = z;
            }
            check(bounced && peakAfterBounce > 2.0f,
                  "elastic Colliders (bounciness 1) rebound a falling Rigidbody");
        }
        {
            // Regression for the thin, non-uniformly scaled Auto floor from the
            // "test2" project. The cube falls a long way in one 0.02 s step; the
            // old manifold missed the bottom corners once they were below the
            // thin slab and let the inelastic cube wedge itself half-way into
            // the floor.
            SceneDocument thinDoc;
            const int thinRoot = thinDoc.RootCollection();
            const int thinGround = thinDoc.AddEmptyObject(thinRoot);
            SceneObject* groundObject = thinDoc.FindObject(thinGround);
            groundObject->mesh = MakeCubeSceneMesh();
            groundObject->transform.scale = {8.551374f, 8.79f, 0.06685749f};
            std::string thinError;
            thinDoc.AddComponent(thinGround, SceneComponentType::Collider, thinError);
            groundObject = thinDoc.FindObject(thinGround);
            groundObject->collider->shape = SceneColliderShape::Auto;
            groundObject->collider->friction = 0.5f;
            groundObject->collider->bounciness = 0.0f;
            const int thinCube = thinDoc.AddEmptyObject(thinRoot);
            SceneObject* thinCubeObject = thinDoc.FindObject(thinCube);
            thinCubeObject->mesh = MakeCubeSceneMesh();
            thinCubeObject->transform.position = {0.0f, 0.0f, 3.18355f};
            thinDoc.AddComponent(thinCube, SceneComponentType::Collider, thinError);
            thinCubeObject = thinDoc.FindObject(thinCube);
            thinCubeObject->collider->shape = SceneColliderShape::Auto;
            thinDoc.AddComponent(thinCube, SceneComponentType::Rigidbody, thinError);
            physics::PhysicsWorld thinWorld;
            thinWorld.Initialize(thinDoc);
            for (int i = 0; i < 400; ++i) thinWorld.Step(thinDoc, 0.02f);
            const SceneObject* thinSettled = thinDoc.FindObject(thinCube);
            const Vec3 thinPosition = thinSettled->transform.position;
            const Vec3 thinRotation = thinSettled->transform.rotation;
            check(std::fabs(thinPosition.z - 0.53343f) < 0.03f &&
                      std::fabs(thinPosition.x) < 0.05f &&
                      std::fabs(thinPosition.y) < 0.05f &&
                      std::fabs(thinRotation.x) < 1.0f &&
                      std::fabs(thinRotation.y) < 1.0f &&
                      std::fabs(thinRotation.z) < 1.0f &&
                      std::fabs(thinWorld.GetVelocity(thinCube).z) < 0.05f,
                  "a cube dropped from a height onto a 0.067 m thin Auto-collider floor comes to rest on top without sinking, bouncing away or spinning");
            // The collision manifold must also recover a cube that is already
            // halfway through the thin floor instead of treating the remaining
            // corners at the top surface as the whole contact.
            thinWorld.SetPosition(thinDoc, thinCube, {0.0f, 0.0f, 0.30f});
            thinWorld.SetRotation(thinDoc, thinCube, {0.0f, 0.0f, 0.0f});
            thinWorld.SetVelocity(thinCube, {});
            for (int i = 0; i < 300; ++i) thinWorld.Step(thinDoc, 0.02f);
            const SceneObject* thinRecovered = thinDoc.FindObject(thinCube);
            check(thinRecovered != nullptr && thinRecovered->transform.position.z > 0.50f &&
                      std::fabs(thinRecovered->transform.rotation.x) < 1.0f,
                  "deep overlap with a thin floor is pushed out to the top surface instead of remaining wedged inside");
        }

        {
            // Regression for the "test3" project: a cube listed before a
            // large, flat, non-uniformly scaled Auto floor. When the static B
            // box owns the reference face, the face manifold must use B's
            // outward normal (-n); passing n made the penetration ~2 m, so the
            // position correction kicked the cube back up by ~0.8 m every
            // landing and it bounced forever without losing height.
            SceneDocument flatDoc;
            const int flatRoot = flatDoc.RootCollection();
            std::string flatError;
            const int flatCube = flatDoc.AddEmptyObject(flatRoot);
            SceneObject* flatCubeObject = flatDoc.FindObject(flatCube);
            flatCubeObject->mesh = MakeCubeSceneMesh();
            flatCubeObject->transform.position = {0.0f, 0.0f, 0.0f};
            flatDoc.AddComponent(flatCube, SceneComponentType::Collider, flatError);
            flatCubeObject = flatDoc.FindObject(flatCube);
            flatCubeObject->collider->shape = SceneColliderShape::Auto;
            flatCubeObject->collider->bounciness = 0.0f;
            flatCubeObject->collider->friction = 0.5f;
            flatDoc.AddComponent(flatCube, SceneComponentType::Rigidbody, flatError);
            const int flatFloor = flatDoc.AddEmptyObject(flatRoot);
            SceneObject* flatFloorObject = flatDoc.FindObject(flatFloor);
            flatFloorObject->mesh = MakeCubeSceneMesh();
            flatFloorObject->transform.position = {0.0f, 0.0f, -17.078838f};
            flatFloorObject->transform.scale = {41.893597f, 31.673597f, 1.0f};
            flatDoc.AddComponent(flatFloor, SceneComponentType::Collider, flatError);
            flatFloorObject = flatDoc.FindObject(flatFloor);
            flatFloorObject->collider->shape = SceneColliderShape::Auto;
            flatFloorObject->collider->bounciness = 0.0f;
            flatFloorObject->collider->friction = 0.5f;
            physics::PhysicsWorld flatWorld;
            flatWorld.Initialize(flatDoc);
            float tailMinZ = 1.0e9f;
            float tailMaxZ = -1.0e9f;
            for (int i = 0; i < 400; ++i) {
                flatWorld.Step(flatDoc, 0.02f);
                if (i >= 300) {
                    const float z = flatDoc.FindObject(flatCube)->transform.position.z;
                    tailMinZ = std::min(tailMinZ, z);
                    tailMaxZ = std::max(tailMaxZ, z);
                }
            }
            const SceneObject* flatSettled = flatDoc.FindObject(flatCube);
            const Vec3 flatPosition = flatSettled->transform.position;
            check(std::fabs(flatPosition.z - (-16.078838f)) < 0.03f &&
                      std::fabs(flatPosition.x) < 0.05f &&
                      std::fabs(flatPosition.y) < 0.05f &&
                      std::fabs(flatWorld.GetVelocity(flatCube).z) < 0.05f &&
                      tailMaxZ - tailMinZ < 0.005f,
                  "a cube dropped onto a large flat Auto floor comes to rest without endlessly bouncing back up (static reference-face manifold regression)");
        }

        {
            // ---- Rigidbody 自动补帧 -----------------------------------------
            // Physics advances in fixed steps (0.02 s). The interpolated pose
            // is sampled between the previous and the current fixed-step pose
            // at alpha = accumulator / fixedInterval; the simulated transform
            // and every script-visible value stay at the current pose.
            SceneDocument interpDoc;
            const int interpRoot = interpDoc.RootCollection();
            const int interpBody = addPhysicsBox(interpDoc, interpRoot, -1, {0.0f, 0.0f, 0.0f},
                                                 {1.0f, 1.0f, 1.0f}, true);
            SceneObject* interpObject = interpDoc.FindObject(interpBody);
            interpObject->rigidbody->useGravity = false;
            interpObject->rigidbody->interpolate = true;
            // A Camera below the body must follow the smooth parent pose.
            const int interpCamera = interpDoc.AddCameraObject(interpRoot);
            {
                SceneObject* cameraObject = interpDoc.FindObject(interpCamera);
                cameraObject->parentObjectId = interpBody;
                cameraObject->collectionId = interpObject->collectionId;
                // Offset along the rotation axis so only the parent's
                // translation / rotation interpolation moves the camera pose.
                cameraObject->transform.position = {0.0f, 0.0f, 1.0f};
            }
            physics::PhysicsWorld interpWorld;
            interpWorld.Initialize(interpDoc);
            interpWorld.SetVelocity(interpBody, {5.0f, 0.0f, 0.0f});
            interpWorld.SetAngularVelocity(interpBody, {0.0f, 0.0f, 2.0f});
            interpWorld.Step(interpDoc, 0.02f);
            Vec3 halfPos{};
            Vec3 halfRot{};
            const bool halfSampled =
                interpWorld.GetInterpolatedPose(interpBody, 0.5f, halfPos, halfRot);
            const Vec3 steppedPos = interpDoc.FindObject(interpBody)->transform.position;
            check(halfSampled && std::fabs(halfPos.x - 0.05f) < 1.0e-4f &&
                      std::fabs(halfPos.z) < 1.0e-4f &&
                      std::fabs(halfRot.z - 1.1459f) < 0.05f &&
                      std::fabs(steppedPos.x - 0.1f) < 1.0e-4f,
                  "自动补帧 samples the Rigidbody between its previous and current fixed pose while physics keeps the current pose");

            interpWorld.ApplyPresentationOverrides(interpDoc, 0.5f);
            const Mat4 interpBodyWorld = interpDoc.WorldMatrix(interpBody);
            const Mat4 interpCameraWorld = interpDoc.WorldMatrix(interpCamera);
            check(interpDoc.HasPresentationOverrides() &&
                      std::fabs(interpBodyWorld.m[0][3] - 0.05f) < 1.0e-4f &&
                      std::fabs(interpCameraWorld.m[0][3] - 0.05f) < 1.0e-4f &&
                      std::fabs(interpCameraWorld.m[1][3]) < 1.0e-4f &&
                      std::fabs(interpCameraWorld.m[2][3] - 1.0f) < 1.0e-4f,
                  "automatic interpolation renders a child Camera at the smooth interpolated parent pose");
            interpDoc.ClearPresentationOverrides();
            check(!interpDoc.HasPresentationOverrides() &&
                      std::fabs(interpDoc.WorldMatrix(interpBody).m[0][3] - 0.1f) < 1.0e-4f,
                  "clearing presentation overrides restores the real, stepped Rigidbody transform");

            // Disabled: the render pose is the current pose (no blend).
            interpDoc.FindObject(interpBody)->rigidbody->interpolate = false;
            interpWorld.Step(interpDoc, 0.02f);
            Vec3 offPos{};
            Vec3 offRot{};
            const bool offSampled =
                interpWorld.GetInterpolatedPose(interpBody, 0.5f, offPos, offRot);
            const Vec3 offNow = interpDoc.FindObject(interpBody)->transform.position;
            interpWorld.ApplyPresentationOverrides(interpDoc, 0.5f);
            check(offSampled && std::fabs(offPos.x - offNow.x) < 1.0e-5f &&
                      !interpDoc.HasPresentationOverrides(),
                  "turning 自动补帧 off renders the current physics pose without an interpolation override");

            // Enabling again starts from the last real pose, no jump.
            interpDoc.FindObject(interpBody)->rigidbody->interpolate = true;
            interpWorld.Step(interpDoc, 0.02f);
            Vec3 togglePos{};
            Vec3 toggleRot{};
            const Vec3 toggleNow = interpDoc.FindObject(interpBody)->transform.position;
            const bool toggleSampled =
                interpWorld.GetInterpolatedPose(interpBody, 0.5f, togglePos, toggleRot);
            check(toggleSampled &&
                      std::fabs(togglePos.x - (offNow.x + toggleNow.x) * 0.5f) < 1.0e-4f,
                  "re-enabling 自动补帧 blends from the previous fixed step instead of jumping");

            // Teleporting through the script API snaps instead of blending
            // from the old pose.
            interpWorld.SetPosition(interpDoc, interpBody, {2.0f, 0.0f, 0.0f});
            Vec3 teleportPos{};
            Vec3 teleportRot{};
            const bool teleportSampled =
                interpWorld.GetInterpolatedPose(interpBody, 0.5f, teleportPos, teleportRot);
            check(teleportSampled && std::fabs(teleportPos.x - 2.0f) < 1.0e-5f,
                  "SetPosition on an auto-interpolating Rigidbody snaps the render pose without a blend");
        }

        // ---- End-to-end player run with a real compiled script ------------
        const std::filesystem::path physicsProject = outputDir / L"physics-e2e";
        std::error_code physicsEc;
        std::filesystem::remove_all(physicsProject, physicsEc);
        std::filesystem::create_directories(physicsProject / L"Assets" / L"Scripts", physicsEc);
        std::filesystem::create_directories(physicsProject / L"Assets" / L"Scenes", physicsEc);
        {
            std::ofstream metadata(physicsProject / L"project.intro", std::ios::binary | std::ios::trunc);
            // Deliberately omit fixedTimestep: the player and script API must
            // fall back to the project default of 0.02 s.
            metadata << "{\n  \"defaultScene\": \"Assets/Scenes/Main.iscene\"\n}\n";
        }
        const std::string physicsProbeSource =
            "class PhysicsProbe : public IE::Component {\n"
            "public:\n"
            "    int fixedCount = 0;\n"
            "    int frames = 0;\n"
            "    int triggerEnters = 0;\n"
            "    void Start() {\n"
            "        IE::Debug::Info(\"PHYS_START \" + std::to_string(IE::Time::GetFixedInterval()));\n"
            "    }\n"
            "    void FixedUpdate() {\n"
            "        fixedCount++;\n"
            "        IE::Rigidbody* rb = GetComponent<IE::Rigidbody>();\n"
            "        if (fixedCount == 1) {\n"
            "            IE::Debug::Info(\"PHYS_FIRST \" + std::to_string(IE::Time::GetFixedTime()) + \" \" + std::to_string(IE::Time::fixedDeltaTime));\n"
            "            const bool rejected = IE::Scene::FindObject(\"Ball\").SetField(\"Transform\", \"position\", IE::FieldValue(IE::Vector3{50.0f, 0.0f, 0.0f}));\n"
            "            const bool rejectedRotation = IE::Scene::FindObject(\"Ball\").SetField(\"Transform\", \"rotation\", IE::FieldValue(IE::Vector3{45.0f, 0.0f, 0.0f}));\n"
            "            IE::Debug::Info(std::string(\"PHYS_LOCK \") + (rejected ? \"1\" : \"0\") + (rejectedRotation ? \"1\" : \"0\"));\n"
            "            IE::Debug::Info(std::string(\"PHYS_HANDLES \") + (rb ? \"1\" : \"0\") + (GetComponent<IE::Collider>() ? \"1\" : \"0\"));\n"
            "            transform_->position = IE::Vector3{99.0f, 0.0f, 0.0f};\n"
            "            if (rb) {\n"
            "                rb->SetPosition(IE::Vector3{0.0f, 0.0f, 4.0f});\n"
            "                IE::Debug::Info(\"PHYS_FORMAT \" + std::to_string(rb->GetPosition().x) + \" \" + std::to_string(rb->GetPosition().z));\n"
            "            }\n"
            "            if (rb) {\n"
            "                const bool before = rb->GetInterpolate();\n"
            "                rb->SetInterpolate(true);\n"
            "                IE::Debug::Info(std::string(\"PHYS_INTERP \") + (before ? \"1\" : \"0\") + (rb->GetInterpolate() ? \"1\" : \"0\"));\n"
            "            }\n"
            "        }\n"
            "        if (fixedCount == 2 && rb) {\n"
            "            IE::Vector3 p = rb->GetPosition();\n"
            "            IE::Vector3 t = transform_->position;\n"
            "            IE::Debug::Info(\"PHYS_AFTER_LOCK \" + std::to_string(p.x) + \" \" + std::to_string(t.x));\n"
            "            rb->SetVelocity(IE::Vector3{0.0f, 0.0f, -4.0f});\n"
            "            rb->AddForce(IE::Vector3{0.0f, 0.0f, -20.0f}, IE::ForceMode::Impulse);\n"
            "            IE::Debug::Info(\"PHYS_VEL \" + std::to_string(rb->GetVelocity().z));\n"
            "        }\n"
            "        if (fixedCount == 3) {\n"
            "            IE::Debug::Info(\"PHYS_FALL \" + std::to_string(rb ? rb->GetPosition().z : -1.0f));\n"
            "            IE::Time::SetFixedInterval(0.1f);\n"
            "            IE::Debug::Info(\"PHYS_NEW_INTERVAL \" + std::to_string(IE::Time::GetFixedInterval()));\n"
            "        }\n"
            "    }\n"
            "    void Update() {\n"
            "        frames++;\n"
            "        if (frames == 30) {\n"
            "            transform_->position = IE::Vector3{77.0f, 0.0f, 5.0f};\n"
            "        }\n"
            "        if (frames == 40) {\n"
            "            IE::Rigidbody* rb = GetComponent<IE::Rigidbody>();\n"
            "            const bool locked = std::fabs(transform_->position.x) < 0.01f && rb != nullptr && std::fabs(rb->GetPosition().x) < 0.01f;\n"
            "            IE::Debug::Info(std::string(\"PHYS_UPDATE_LOCK \") + (locked ? \"ok\" : \"bad\"));\n"
            "        }\n"
            "        if (frames == 60) {\n"
            "            IE::Rigidbody* rb = GetComponent<IE::Rigidbody>();\n"
            "            const bool resting = rb != nullptr && std::fabs(rb->GetPosition().z - 1.0f) < 0.06f;\n"
            "            IE::Debug::Info(std::string(\"PHYS_END \") + std::to_string(fixedCount) + \" \" + (resting ? \"rest\" : \"moving\") + \" \" + std::to_string(triggerEnters) + \" \" + std::to_string(IE::Time::GetFixedInterval()));\n"
            "        }\n"
            "    }\n"
            "    void OnTriggerEnter(IE::Collider* other) {\n"
            "        triggerEnters++;\n"
            "        IE::Debug::Info(std::string(\"PHYS_TRIGGER \") + (other ? other->Object().GetName() : std::string(\"null\")));\n"
            "    }\n"
            "};\n";
        {
            std::ofstream script(physicsProject / L"Assets" / L"Scripts" / L"PhysicsProbe.cpp",
                                 std::ios::binary | std::ios::trunc);
            script << physicsProbeSource;
        }
        SceneDocument physicsE2eDoc;
        const int pRoot = physicsE2eDoc.RootCollection();
        // Static solid ground: Box Collider 20 x 20 x 1 with top at z = 0.
        const int pGround = physicsE2eDoc.AddEmptyObject(pRoot);
        physicsE2eDoc.FindObject(pGround)->name = "Ground";
        physicsE2eDoc.FindObject(pGround)->transform.position = {0.0f, 0.0f, -0.5f};
        {
            std::string error;
            physicsE2eDoc.AddComponent(pGround, SceneComponentType::Collider, error);
            SceneCollider& groundCollider = *physicsE2eDoc.FindObject(pGround)->collider;
            groundCollider.shape = SceneColliderShape::Box;
            groundCollider.boxScale = {20.0f, 20.0f, 1.0f};
            groundCollider.friction = 0.6f;
        }
        // Moving body: own Collider is a trigger, its child "Foot" is the
        // solid box that lands on the ground; a script probes the API.
        const int pBall = physicsE2eDoc.AddEmptyObject(pRoot);
        SceneObject* pBallObject = physicsE2eDoc.FindObject(pBall);
        pBallObject->name = "Ball";
        pBallObject->transform.position = {0.0f, 0.0f, 4.0f};
        {
            std::string error;
            physicsE2eDoc.AddComponent(pBall, SceneComponentType::Collider, error);
            physicsE2eDoc.AddComponent(pBall, SceneComponentType::Rigidbody, error);
            pBallObject = physicsE2eDoc.FindObject(pBall);
            pBallObject->collider->isTrigger = true;
            pBallObject->collider->shape = SceneColliderShape::Box;
            pBallObject->collider->boxScale = {1.0f, 1.0f, 1.0f};
            pBallObject->rigidbody->mass = 2.0f;
            pBallObject->rigidbody->drag = 0.0f;
            pBallObject->rigidbody->angularDrag = 0.0f;
            pBallObject->rigidbody->useGravity = true;
            SceneScriptInstance probe;
            probe.path = "Assets/Scripts/PhysicsProbe.cpp";
            probe.className = "PhysicsProbe";
            pBallObject->scripts.push_back(probe);
        }
        const int pFoot = physicsE2eDoc.AddEmptyObject(pRoot);
        {
            SceneObject* foot = physicsE2eDoc.FindObject(pFoot);
            foot->name = "Foot";
            foot->parentObjectId = pBall;
            foot->transform.position = {0.0f, 0.0f, -0.5f};
            std::string error;
            physicsE2eDoc.AddComponent(pFoot, SceneComponentType::Collider, error);
            foot = physicsE2eDoc.FindObject(pFoot);
            foot->collider->shape = SceneColliderShape::Box;
            foot->collider->boxScale = {0.8f, 0.8f, 1.0f};
        }
        // Trigger zone the ball passes through while falling.
        const int pZone = physicsE2eDoc.AddEmptyObject(pRoot);
        physicsE2eDoc.FindObject(pZone)->name = "Zone";
        physicsE2eDoc.FindObject(pZone)->transform.position = {0.0f, 0.0f, 2.5f};
        {
            std::string error;
            physicsE2eDoc.AddComponent(pZone, SceneComponentType::Collider, error);
            SceneCollider& zoneCollider = *physicsE2eDoc.FindObject(pZone)->collider;
            zoneCollider.shape = SceneColliderShape::Box;
            zoneCollider.boxScale = {3.0f, 3.0f, 0.5f};
            zoneCollider.isTrigger = true;
        }
        physicsE2eDoc.AddCameraObject(pRoot);
        const bool physicsSceneSaved =
            physicsE2eDoc.SaveToFile(physicsProject / L"Assets" / L"Scenes" / L"Main.iscene");
        const ScriptBuildResult physicsBuild = CompileProjectScripts(physicsProject, physicsE2eDoc);
        const int physicsExit =
            physicsBuild.success ? RunPlayer(physicsProject, true, 60, std::filesystem::path(), false)
                                 : -1;
        std::ifstream physicsLog(physicsProject / L".intro_build" / L"run.log", std::ios::binary);
        const std::string physicsLogText((std::istreambuf_iterator<char>(physicsLog)),
                                         std::istreambuf_iterator<char>());
        const auto hasPhysicsLog = [&](const char* text) {
            return physicsLogText.find(text) != std::string::npos;
        };
        check(physicsSceneSaved && physicsBuild.success && physicsExit == 0,
              "the physics end-to-end project saves, its script compiles and the player exits cleanly");
        check(hasPhysicsLog("PHYS_START 0.020000") &&
                  hasPhysicsLog("PHYS_FIRST 0.020000 0.020000") &&
                  hasPhysicsLog("PHYS_HANDLES 11") && hasPhysicsLog("PHYS_LOCK 00") &&
                  hasPhysicsLog("PHYS_FORMAT 0.000000 4.000000"),
              "FixedUpdate starts after one default 0.02 s interval, Component::GetComponent finds Rigidbody and Collider handles, and writes to a Rigidbody object's Transform are rejected");
        check(hasPhysicsLog("PHYS_AFTER_LOCK 0.000000 0.000000") &&
                  hasPhysicsLog("PHYS_VEL -14.000000"),
              "direct Transform writes are overwritten by physics and Rigidbody forces use the body mass (Impulse on mass 2)");
        check(hasPhysicsLog("PHYS_INTERP 01"),
              "the Rigidbody script API reports 自动补帧 off by default and SetInterpolate(true) enables it live");
        check(hasPhysicsLog("PHYS_FALL ") && hasPhysicsLog("PHYS_NEW_INTERVAL 0.100000") &&
                  hasPhysicsLog("PHYS_TRIGGER Zone") &&
                  hasPhysicsLog("PHYS_UPDATE_LOCK ok") &&
                  hasPhysicsLog("PHYS_END 12 rest 2 0.100000"),
              "the FixedUpdate interval can be changed at runtime (0.1 s), trigger callbacks fire while falling, Update Transform writes stay locked, and the body comes to rest on its child collider at z = 1");

        // ---- Default FixedUpdate interval and Collider dropdowns ---------
        {
            const std::filesystem::path intervalProject = outputDir / L"physics-default-interval";
            std::error_code intervalEc;
            std::filesystem::create_directories(intervalProject, intervalEc);
            {
                std::ofstream metadata(intervalProject / L"project.intro",
                                       std::ios::binary | std::ios::trunc);
                metadata << "{\n  \"name\": \"defaults\"\n}\n";
            }
            EditorWorkspace intervalWorkspace(fonts, intervalProject);
            check(std::fabs(intervalWorkspace.ProjectFixedInterval() - 0.02f) < 1.0e-6f &&
                      std::fabs(IE::Detail::g_fixedInterval - 0.02f) < 1.0e-6f &&
                      std::fabs(IE::Time::fixedDeltaTime - 0.02f) < 1.0e-6f,
                  "projects without fixedTimestep default to 0.02 s in the editor, player runtime and script API");
        }
        {
            // A Collider-only object has no Light. Opening its 形状 dropdown
            // used to fall through to the Light-only popup layout branch and
            // close immediately, so the options could never be picked.
            const std::filesystem::path dropdownScenePath =
                outputDir / L"physics-collider-dropdown.iscene";
            SceneDocument dropdownDoc;
            const int dropdownObject = dropdownDoc.AddEmptyObject(dropdownDoc.RootCollection());
            dropdownDoc.FindObject(dropdownObject)->name = "ColliderOnly";
            std::string dropdownError;
            dropdownDoc.AddComponent(dropdownObject, SceneComponentType::Collider, dropdownError);
            check(!dropdownDoc.FindObject(dropdownObject)->light.has_value() &&
                      dropdownDoc.SaveToFile(dropdownScenePath),
                  "the collider dropdown fixture is a Collider-only object without a Light");

            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int dropdownPanel = ws.OpenSceneEditor(dropdownScenePath);
            UiInput idle;
            idle.time = 400.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)ws.Update(idle);
            auto advance = [&]() {
                idle.time += 0.05;
                return idle.time;
            };
            auto clickAt = [&](float x, float y) {
                idle.mouseX = x;
                idle.mouseY = y;
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)ws.Update(down);
                UiInput up = down;
                up.time = advance();
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
            };
            for (int row = 0; row < ws.OutlinerRowCount(dropdownPanel); ++row) {
                if (ws.OutlinerRowId(dropdownPanel, row) != dropdownObject) continue;
                const Rect rowRect = ws.OutlinerRowRect(dropdownPanel, row);
                if (rowRect.w > 1.0f && rowRect.h > 1.0f) {
                    clickAt(rowRect.center().x, rowRect.center().y);
                }
                break;
            }
            check(ws.ActiveObjectId(dropdownPanel) == dropdownObject,
                  "the Collider-only dropdown fixture is selected in the properties panel");
            auto revealField = [&](ScenePropertyField field) {
                for (int attempt = 0; attempt < 64; ++attempt) {
                    const Rect prop = ws.ScenePropertiesRect(dropdownPanel);
                    const Rect fieldRect =
                        ws.ScenePropertyFieldRect(dropdownPanel, field);
                    if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) return false;
                    if (fieldRect.y >= prop.y + 34.0f &&
                        fieldRect.bottom() <= prop.bottom() - 2.0f) {
                        return true;
                    }
                    UiInput scroll;
                    scroll.time = advance();
                    scroll.mouseX = prop.center().x;
                    scroll.mouseY = prop.center().y;
                    scroll.scrollY = fieldRect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                    (void)ws.Update(scroll);
                }
                return false;
            };
            const bool shapeVisible = revealField(ScenePropertyField::ColliderShape);
            const Rect shapeRect =
                ws.ScenePropertyFieldRect(dropdownPanel, ScenePropertyField::ColliderShape);
            if (shapeVisible) clickAt(shapeRect.center().x, shapeRect.center().y);
            check(shapeVisible && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::ColliderShape &&
                      ws.PropertyPopupItemCount() == 3 &&
                      ws.PropertyPopupItemLabelAt(0) == "自动（网格）" &&
                      ws.PropertyPopupItemLabelAt(1) == "正方体" &&
                      ws.PropertyPopupItemLabelAt(2) == "胶囊" &&
                      ws.PropertyPopupSelectedIndex() == 0,
                  "clicking the Collider 形状 field keeps its dropdown open with 自动/正方体/胶囊 choices");
            if (ws.PropertyDropdownOpen() && ws.PropertyPopupItemCount() == 3) {
                const Rect cubeOption = ws.PropertyPopupItemRect(1);
                clickAt(cubeOption.center().x, cubeOption.center().y);
            }
            const bool choseBox = !ws.PropertyDropdownOpen();
            const bool shapeStillVisible =
                revealField(ScenePropertyField::ColliderShape);
            const Rect shapeRectAgain =
                ws.ScenePropertyFieldRect(dropdownPanel, ScenePropertyField::ColliderShape);
            if (shapeStillVisible) {
                clickAt(shapeRectAgain.center().x, shapeRectAgain.center().y);
            }
            check(choseBox && shapeStillVisible && ws.PropertyDropdownOpen() &&
                      ws.PropertyPopupSelectedIndex() == 1,
                  "picking 正方体 from the Collider 形状 dropdown applies the value and shows it as current");
            if (ws.PropertyDropdownOpen() && ws.PropertyPopupItemCount() == 3) {
                const Rect capsuleOption = ws.PropertyPopupItemRect(2);
                clickAt(capsuleOption.center().x, capsuleOption.center().y);
            }
            const bool directionVisible =
                revealField(ScenePropertyField::ColliderCapsuleDirection);
            const Rect directionRect = ws.ScenePropertyFieldRect(
                dropdownPanel, ScenePropertyField::ColliderCapsuleDirection);
            if (directionVisible) {
                clickAt(directionRect.center().x, directionRect.center().y);
            }
            const bool directionOpen = ws.PropertyDropdownOpen() &&
                                       ws.PropertyDropdownField() ==
                                           ScenePropertyField::ColliderCapsuleDirection &&
                                       ws.PropertyPopupItemCount() == 3 &&
                                       ws.PropertyPopupItemLabelAt(0) == "X" &&
                                       ws.PropertyPopupItemLabelAt(1) == "Y" &&
                                       ws.PropertyPopupItemLabelAt(2) == "Z" &&
                                       ws.PropertyPopupSelectedIndex() == 1;
            check(directionVisible && directionOpen,
                  "after switching to Capsule the 方向 dropdown opens for the same Collider-only object");
            if (ws.PropertyDropdownOpen() && ws.PropertyPopupItemCount() == 3) {
                const Rect xOption = ws.PropertyPopupItemRect(0);
                clickAt(xOption.center().x, xOption.center().y);
            }
            const bool xStillVisible = revealField(ScenePropertyField::ColliderCapsuleDirection);
            const Rect directionAgain = ws.ScenePropertyFieldRect(
                dropdownPanel, ScenePropertyField::ColliderCapsuleDirection);
            if (xStillVisible) {
                clickAt(directionAgain.center().x, directionAgain.center().y);
            }
            check(directionOpen && xStillVisible && ws.PropertyDropdownOpen() &&
                      ws.PropertyPopupSelectedIndex() == 0,
                  "picking X from the Capsule 方向 dropdown applies the value and shows it as current");

            // ---- Auto (mesh) collider: no editable relative transform ------
            if (ws.PropertyDropdownOpen()) {
                UiInput closeDropdown;
                closeDropdown.time = advance();
                closeDropdown.mouseX = idle.mouseX;
                closeDropdown.mouseY = idle.mouseY;
                closeDropdown.keys = {GLFW_KEY_ESCAPE};
                (void)ws.Update(closeDropdown);
            }
            auto chooseShape = [&](int option) {
                if (!revealField(ScenePropertyField::ColliderShape)) {
                    return false;
                }
                const Rect field = ws.ScenePropertyFieldRect(
                    dropdownPanel, ScenePropertyField::ColliderShape);
                if (field.w <= 1.0f) {
                    return false;
                }
                clickAt(field.center().x, field.center().y);
                if (!ws.PropertyDropdownOpen() || ws.PropertyPopupItemCount() != 3) {
                    return false;
                }
                const Rect item = ws.PropertyPopupItemRect(option);
                clickAt(item.center().x, item.center().y);
                return !ws.PropertyDropdownOpen();
            };
            const bool choseBoxAgain = chooseShape(1);
            std::string boxFieldError;
            const bool boxFieldsEditable =
                choseBoxAgain &&
                ws.SetSceneColliderFieldForPreview(dropdownPanel, dropdownObject,
                                                   ScenePropertyField::ColliderBoxPositionX, 2.5f,
                                                   &boxFieldError) &&
                ws.SetSceneColliderFieldForPreview(dropdownPanel, dropdownObject,
                                                   ScenePropertyField::ColliderBoxRotationY, 45.0f,
                                                   &boxFieldError) &&
                ws.SetSceneColliderFieldForPreview(dropdownPanel, dropdownObject,
                                                   ScenePropertyField::ColliderBoxScaleZ, 2.0f,
                                                   &boxFieldError);
            SceneCollider boxCollider;
            const bool boxFieldsSet =
                boxFieldsEditable &&
                ws.SceneObjectColliderForPreview(dropdownPanel, dropdownObject, &boxCollider) &&
                boxCollider.boxPosition.x == 2.5f && boxCollider.boxRotation.y == 45.0f &&
                boxCollider.boxScale.z == 2.0f;

            // A Cube collider still supports G in Collider edit mode; cancel it.
            const Rect viewport = ws.SceneMeshViewportRect(dropdownPanel);
            ws.SetSceneColliderEditModeForPreview(dropdownPanel, true);
            UiInput boxGrab;
            boxGrab.time = advance();
            boxGrab.mouseX = viewport.center().x;
            boxGrab.mouseY = viewport.center().y;
            boxGrab.keys = {GLFW_KEY_G};
            (void)ws.Update(boxGrab);
            const bool boxGrabStarts = ws.SceneTransformModalActive();
            UiInput cancelGrab;
            cancelGrab.time = advance();
            cancelGrab.mouseX = viewport.center().x;
            cancelGrab.mouseY = viewport.center().y;
            cancelGrab.keys = {GLFW_KEY_ESCAPE};
            (void)ws.Update(cancelGrab);
            const bool boxGrabCancelled = !ws.SceneTransformModalActive();

            // Switching to Auto clears the cube offsets.
            const bool choseAuto = chooseShape(0);
            SceneCollider autoCollider;
            const bool autoReset =
                choseAuto &&
                ws.SceneObjectColliderForPreview(dropdownPanel, dropdownObject, &autoCollider) &&
                autoCollider.shape == SceneColliderShape::Auto &&
                autoCollider.boxPosition.x == 0.0f && autoCollider.boxPosition.y == 0.0f &&
                autoCollider.boxPosition.z == 0.0f && autoCollider.boxRotation.x == 0.0f &&
                autoCollider.boxRotation.y == 0.0f && autoCollider.boxRotation.z == 0.0f &&
                autoCollider.boxScale.x == 1.0f && autoCollider.boxScale.y == 1.0f &&
                autoCollider.boxScale.z == 1.0f;
            check(boxFieldsSet && boxGrabStarts && boxGrabCancelled && autoReset,
                  "Cube collider fields/G still work and switching to Auto (mesh) clears its relative transform");

            // Auto rows and numeric edits are rejected.
            const bool autoHidesRows =
                ws.ScenePropertyFieldRect(dropdownPanel,
                                          ScenePropertyField::ColliderBoxPositionX).w <= 1.0f &&
                ws.ScenePropertyFieldRect(dropdownPanel,
                                          ScenePropertyField::ColliderBoxRotationX).w <= 1.0f &&
                ws.ScenePropertyFieldRect(dropdownPanel,
                                          ScenePropertyField::ColliderBoxScaleX).w <= 1.0f;
            std::string autoFieldError;
            const bool autoRejectsEdit = !ws.SetSceneColliderFieldForPreview(
                dropdownPanel, dropdownObject, ScenePropertyField::ColliderBoxPositionX, 9.0f,
                &autoFieldError);
            SceneCollider autoAfterEdit;
            const bool autoFieldUnchanged =
                ws.SceneObjectColliderForPreview(dropdownPanel, dropdownObject, &autoAfterEdit) &&
                autoAfterEdit.boxPosition.x == 0.0f;
            check(autoHidesRows && autoRejectsEdit && !autoFieldError.empty() &&
                      autoFieldUnchanged,
                  "Auto (mesh) collider hides relative position/rotation/scale and rejects numeric edits");

            // G / R / S must be consumed as no-ops while editing an Auto collider.
            bool transformKeysNoop = true;
            for (int key : {GLFW_KEY_G, GLFW_KEY_R, GLFW_KEY_S}) {
                UiInput keyInput;
                keyInput.time = advance();
                keyInput.mouseX = viewport.center().x;
                keyInput.mouseY = viewport.center().y;
                keyInput.keys = {key};
                (void)ws.Update(keyInput);
                transformKeysNoop = transformKeysNoop && !ws.SceneTransformModalActive();
            }
            SceneCollider autoAfterKeys;
            const bool autoStillUnchanged =
                ws.SceneObjectColliderForPreview(dropdownPanel, dropdownObject, &autoAfterKeys) &&
                autoAfterKeys.boxPosition.x == 0.0f && autoAfterKeys.boxRotation.y == 0.0f &&
                autoAfterKeys.boxScale.z == 1.0f;
            const Vec3 objectPositionAfterKeys =
                ws.SceneObjectPosition(dropdownPanel, dropdownObject);
            check(transformKeysNoop && autoStillUnchanged &&
                      objectPositionAfterKeys.x == 0.0f &&
                      objectPositionAfterKeys.y == 0.0f && objectPositionAfterKeys.z == 0.0f,
                  "G / R / S do not start a transform for an Auto (mesh) collider or leak into the object transform");
            ws.SetSceneColliderEditModeForPreview(dropdownPanel, false);
        }
        {
            // ---- Rigidbody 自动补帧 inspector toggle -------------------------
            const std::filesystem::path toggleScenePath =
                outputDir / L"physics-interpolate-toggle.iscene";
            SceneDocument toggleDoc;
            const int toggleObjectId = toggleDoc.AddEmptyObject(toggleDoc.RootCollection());
            toggleDoc.FindObject(toggleObjectId)->name = "InterpolateBody";
            std::string toggleError;
            toggleDoc.AddComponent(toggleObjectId, SceneComponentType::Rigidbody, toggleError);
            const bool toggleSaved = toggleDoc.SaveToFile(toggleScenePath);

            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int togglePanel = ws.OpenSceneEditor(toggleScenePath);
            UiInput idle;
            idle.time = 600.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)ws.Update(idle);
            auto advance = [&]() {
                idle.time += 0.05;
                return idle.time;
            };
            auto clickAt = [&](float x, float y) {
                idle.mouseX = x;
                idle.mouseY = y;
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)ws.Update(down);
                UiInput up = down;
                up.time = advance();
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
            };
            for (int row = 0; row < ws.OutlinerRowCount(togglePanel); ++row) {
                if (ws.OutlinerRowId(togglePanel, row) != toggleObjectId) continue;
                const Rect rowRect = ws.OutlinerRowRect(togglePanel, row);
                if (rowRect.w > 1.0f && rowRect.h > 1.0f) {
                    clickAt(rowRect.center().x, rowRect.center().y);
                }
                break;
            }
            bool reveal = false;
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(togglePanel);
                const Rect fieldRect = ws.ScenePropertyFieldRect(
                    togglePanel, ScenePropertyField::RigidbodyInterpolate);
                if (fieldRect.w > 1.0f && fieldRect.h > 1.0f &&
                    fieldRect.y >= prop.y + 34.0f &&
                    fieldRect.bottom() <= prop.bottom() - 2.0f) {
                    reveal = true;
                    break;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = fieldRect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            SceneRigidbody beforeToggle;
            const bool toggleDefaultOff =
                ws.ActiveObjectId(togglePanel) == toggleObjectId &&
                ws.SceneObjectRigidbodyForPreview(togglePanel, toggleObjectId, &beforeToggle) &&
                !beforeToggle.interpolate;
            const Rect toggleRect = ws.ScenePropertyFieldRect(
                togglePanel, ScenePropertyField::RigidbodyInterpolate);
            if (reveal && toggleRect.w > 1.0f && toggleRect.h > 1.0f) {
                clickAt(toggleRect.center().x, toggleRect.center().y);
            }
            SceneRigidbody afterToggle;
            const bool toggleOn =
                ws.SceneObjectRigidbodyForPreview(togglePanel, toggleObjectId, &afterToggle) &&
                afterToggle.interpolate;
            check(toggleSaved && toggleDefaultOff && reveal && toggleOn,
                  "the Rigidbody 自动补帧 inspector row is shown as an off-by-default toggle and clicking it enables interpolation");
            const Rect toggleRectAgain = ws.ScenePropertyFieldRect(
                togglePanel, ScenePropertyField::RigidbodyInterpolate);
            if (toggleRectAgain.w > 1.0f && toggleRectAgain.h > 1.0f) {
                clickAt(toggleRectAgain.center().x, toggleRectAgain.center().y);
            }
            SceneRigidbody offAgain;
            const bool toggleOff =
                ws.SceneObjectRigidbodyForPreview(togglePanel, toggleObjectId, &offAgain) &&
                !offAgain.interpolate;
            check(toggleOff,
                  "clicking the Rigidbody 自动补帧 toggle again turns interpolation back off");
        }
    }
