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
        check(addedCollider && addedBody && !duplicateCollider && boxObject->collider.has_value() &&
                  boxObject->rigidbody.has_value() &&
                  physicsDoc.HasComponent(boxId, SceneComponentType::Collider) &&
                  physicsDoc.HasComponent(boxId, SceneComponentType::Rigidbody),
              "Collider and Rigidbody can be added once per object");
        boxObject = physicsDoc.FindObject(boxId);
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
                  !loadedBox->rigidbody->useGravity,
              "Collider and Rigidbody fields survive a scene save/load round trip");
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
            check(removedBody && removedCollider && !physicsDoc.FindObject(boxId)->rigidbody.has_value() &&
                      !physicsDoc.FindObject(boxId)->collider.has_value() &&
                      physicsDoc.FindObject(boxId)->components.size() == 1,
                  "Collider and Rigidbody components can be removed again");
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

        // ---- End-to-end player run with a real compiled script ------------
        const std::filesystem::path physicsProject = outputDir / L"physics-e2e";
        std::error_code physicsEc;
        std::filesystem::remove_all(physicsProject, physicsEc);
        std::filesystem::create_directories(physicsProject / L"Assets" / L"Scripts", physicsEc);
        std::filesystem::create_directories(physicsProject / L"Assets" / L"Scenes", physicsEc);
        {
            std::ofstream metadata(physicsProject / L"project.intro", std::ios::binary | std::ios::trunc);
            metadata << "{\n  \"defaultScene\": \"Assets/Scenes/Main.iscene\",\n"
                        "  \"fixedTimestep\": 0.05\n}\n";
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
            "            IE::Debug::Info(std::string(\"PHYS_END \") + (fixedCount == 11 ? \"11\" : \"bad\") + \" \" + (resting ? \"rest\" : \"moving\") + \" \" + std::to_string(triggerEnters) + \" \" + std::to_string(IE::Time::GetFixedInterval()));\n"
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
        check(hasPhysicsLog("PHYS_START 0.050000") &&
                  hasPhysicsLog("PHYS_FIRST 0.050000 0.050000") &&
                  hasPhysicsLog("PHYS_HANDLES 11") && hasPhysicsLog("PHYS_LOCK 00") &&
                  hasPhysicsLog("PHYS_FORMAT 0.000000 4.000000"),
              "FixedUpdate starts after one 0.05 s interval, Component::GetComponent finds Rigidbody and Collider handles, and writes to a Rigidbody object's Transform are rejected");
        check(hasPhysicsLog("PHYS_AFTER_LOCK 0.000000 0.000000") &&
                  hasPhysicsLog("PHYS_VEL -14.000000"),
              "direct Transform writes are overwritten by physics and Rigidbody forces use the body mass (Impulse on mass 2)");
        check(hasPhysicsLog("PHYS_FALL ") && hasPhysicsLog("PHYS_NEW_INTERVAL 0.100000") &&
                  hasPhysicsLog("PHYS_TRIGGER Zone") &&
                  hasPhysicsLog("PHYS_UPDATE_LOCK ok") &&
                  hasPhysicsLog("PHYS_END 11 rest 2 0.100000"),
              "the FixedUpdate interval can be changed at runtime (0.1 s), trigger callbacks fire while falling, Update Transform writes stay locked, and the body comes to rest on its child collider at z = 1");
    }
