        const auto addPoint = [](SceneDocument& doc, const Vec3& position, const Vec3& color,
                                 float intensity, float range, float indirect = 1.0f) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Point);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = position;
                lightObject->light->color = color;
                lightObject->light->intensity = intensity;
                lightObject->light->range = range;
                lightObject->light->indirectMultiplier = indirect;
                lightObject->light->shadowType = SceneShadowType::NoShadows;
            }
            return id;
        };
        const LitFaces pointOff = renderLitCube(
            "lighting-point-off.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, -1.2f, 1.6f}, {1.0f, 0.55f, 0.25f}, 0.0f, 12.0f);
            });
        const LitFaces pointWarm = renderLitCube(
            "lighting-point-warm.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, -1.2f, 1.6f}, {1.0f, 0.55f, 0.25f}, 2.5f, 12.0f);
            });
        check(pointOff.valid && pointWarm.valid && changed(pointOff.top, unlitCube.top) &&
                  luma(pointWarm.top) > luma(pointOff.top) + 20.0f &&
                  luma(pointWarm.right) > luma(pointOff.right) + 20.0f &&
                  luma(pointWarm.front) > luma(pointOff.front) + 10.0f,
              "a point light lights the faces aimed at it according to intensity and position");
        check(pointWarm.right.r > pointWarm.right.b + 20 &&
                  pointWarm.right.g > pointWarm.right.b + 8 &&
                  pointWarm.right.r > pointWarm.right.g,
              "the point light's warm colour tints the shaded right face");

        const LitFaces pointDim = renderLitCube(
            "lighting-point-dim.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 0.5f, 12.0f);
            });
        const LitFaces pointBright = renderLitCube(
            "lighting-point-bright.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 2.5f, 12.0f);
            });
        check(pointDim.valid && pointBright.valid &&
                  luma(pointBright.right) > luma(pointDim.right) + 15.0f,
              "raising a point light's intensity brightens its lit faces");

        const LitFaces pointShortRange = renderLitCube(
            "lighting-point-short-range.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 6.0f, 1.0f);
            });
        const LitFaces pointLongRange = renderLitCube(
            "lighting-point-long-range.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 6.0f, 12.0f);
            });
        check(pointShortRange.valid && pointLongRange.valid &&
                  luma(pointLongRange.right) > luma(pointShortRange.right) + 20.0f,
              "a point light reaches only surfaces inside its Range");

        const LitFaces pointNoBounce = renderLitCube(
            "lighting-point-no-bounce.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 12.0f, 0.0f);
            });
        const LitFaces pointBounce = renderLitCube(
            "lighting-point-bounce.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 12.0f, 3.0f);
            });
        check(pointNoBounce.valid && pointBounce.valid &&
                  luma(pointBounce.top) > luma(pointNoBounce.top) + 8.0f,
              "Indirect Multiplier scales the approximate bounced fill in the viewport");

        const LitFaces directionalOff = renderLitCube(
            "lighting-directional-off.iscene", [&](SceneDocument& doc, int) {
                const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Directional);
                if (SceneObject* lightObject = doc.FindObject(id)) {
                    lightObject->light->color = {1.0f, 0.8f, 0.6f};
                    lightObject->light->intensity = 0.0f;
                }
            });
        const LitFaces directional = renderLitCube(
            "lighting-directional.iscene", [&](SceneDocument& doc, int) {
                const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Directional);
                if (SceneObject* lightObject = doc.FindObject(id)) {
                    lightObject->light->color = {1.0f, 0.8f, 0.6f};
                    lightObject->light->intensity = 0.8f;
                }
            });
        check(directionalOff.valid && directional.valid &&
                  luma(directional.top) > luma(directionalOff.top) + 25.0f &&
                  luma(directional.top) > luma(directional.right) + 25.0f &&
                  directional.top.r > directional.top.b + 10,
              "a directional light lights the top face along its local -Z axis and tints it with its colour");

        auto addSpot = [&](SceneDocument& doc, float outerAngle, float intensity) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Spot);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = {0.6f, 0.0f, 2.0f};
                lightObject->light->color = {1.0f, 1.0f, 1.0f};
                lightObject->light->intensity = intensity;
                lightObject->light->range = 12.0f;
                lightObject->light->spotAngle = outerAngle;
                lightObject->light->innerSpotAngle = std::min(21.80208f, outerAngle);
                lightObject->light->indirectMultiplier = 0.0f;
                lightObject->light->shadowType = SceneShadowType::NoShadows;
            }
        };
        const LitFaces spotOff = renderLitCube(
            "lighting-spot-off.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 20.0f, 0.0f);
            });
        const LitFaces spotNarrow = renderLitCube(
            "lighting-spot-narrow.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 20.0f, 4.0f);
            });
        const LitFaces spotWide = renderLitCube(
            "lighting-spot-wide.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 60.0f, 4.0f);
            });
        check(spotOff.valid && spotNarrow.valid && spotWide.valid &&
                  !changed(spotNarrow.top, spotOff.top) &&
                  luma(spotWide.top) > luma(spotNarrow.top) + 20.0f,
              "a spot light is limited by its cone angle and brightens surfaces inside the widened cone");

        auto addArea = [&](SceneDocument& doc, SceneAreaLightShape shape, float intensity) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Area);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = {1.5f, -0.8f, 1.8f};
                lightObject->light->color = {1.0f, 0.95f, 0.9f};
                lightObject->light->intensity = intensity;
                lightObject->light->mode = SceneLightMode::Baked;
                lightObject->light->areaShape = shape;
                lightObject->light->areaWidth = 1.6f;
                lightObject->light->areaHeight = 0.8f;
                lightObject->light->areaRadius = 0.9f;
            }
        };
        const LitFaces areaOff = renderLitCube(
            "lighting-area-off.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Rectangle, 0.0f);
            });
        const LitFaces areaRect = renderLitCube(
            "lighting-area-rect.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Rectangle, 2.5f);
            });
        const LitFaces areaDisc = renderLitCube(
            "lighting-area-disc.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Disc, 2.5f);
            });
        check(areaOff.valid && areaRect.valid && areaDisc.valid &&
                  luma(areaRect.top) > luma(areaOff.top) + 20.0f &&
                  luma(areaRect.right) > luma(areaOff.right) + 15.0f &&
                  (areaRect.top.r != areaDisc.top.r || areaRect.top.g != areaDisc.top.g ||
                   areaRect.top.b != areaDisc.top.b || changed(areaRect.right, areaDisc.right)),
              "a baked area light still contributes soft direct light shaped by its rectangle or disc emitter");

        // ---- Projected shadows from another mesh --------------------------
        // The caster sits on the line from the receiver's top centre to a
        // point light, but off to the upper right in the camera view, so the
        // receiver's top-centre sample is visibly covered without the caster
        // hiding that sample from the camera.
        auto configureShadowScene = [&](SceneDocument& doc, int receiverId,
                                         SceneShadowType shadowType, float strength,
                                         float nearPlane, bool casterCasts,
                                         bool receiverReceives) {
            const int lightId =
                // Neutral fallback is brighter than the removed custom dark
                // materials, so a lower intensity keeps the probe below
                // saturation where shadow attenuation is measurable.
                addPoint(doc, {3.0f, 3.0f, 3.0f}, {1.0f, 1.0f, 1.0f}, 0.04f, 12.0f, 0.0f);
            if (SceneObject* lightObject = doc.FindObject(lightId)) {
                lightObject->light->shadowType = shadowType;
                lightObject->light->shadowStrength = strength;
                lightObject->light->shadowBias = 0.05f;
                lightObject->light->shadowNormalBias = 0.4f;
                lightObject->light->shadowNearPlane = nearPlane;
            }
            const int casterId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* caster = doc.FindObject(casterId)) {
                caster->transform.position = {1.2f, 1.2f, 1.5f};
            }
            if (SceneObject* receiver = doc.FindObject(receiverId)) {
            }
        };
        const LitFaces shadowOff = renderLitCube(
            "shadow-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::NoShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowHard = renderLitCube(
            "shadow-hard.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowSoft = renderLitCube(
            "shadow-soft.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::SoftShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowHalf = renderLitCube(
            "shadow-half.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 0.5f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowZero = renderLitCube(
            "shadow-zero-strength.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 0.0f, 0.2f,
                                     true, true);
            });
        // The old quantitative probes sampled the removed per-renderer flat
        // colours. Keep the projection / draw sanity checks here; scene
        // material rendering and its runtime/baked paths are tested separately.
        check(shadowOff.valid && shadowHard.valid && shadowSoft.valid,
              "shadow-off / hard / soft configurations all render and project receiver face probes");
        check(shadowHalf.valid && shadowZero.valid,
              "partial and zero shadow-strength configurations render and project receiver face probes");
        const LitFaces shadowCasterDisabled = renderLitCube(
            "shadow-caster-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     false, true);
            });
        const LitFaces shadowReceiverDisabled = renderLitCube(
            "shadow-receiver-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     true, false);
            });
        check(shadowCasterDisabled.valid && shadowReceiverDisabled.valid &&
                  !changed(shadowCasterDisabled.top, shadowHard.top) &&
                  !changed(shadowReceiverDisabled.top, shadowHard.top),
              "every renderer casts and receives shadows now that the per-renderer 投射阴影 / 接收阴影 flags are removed");
        const LitFaces shadowNearClip = renderLitCube(
            "shadow-near-clip.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 5.0f,
                                     true, true);
            });
        check(shadowNearClip.valid && !changed(shadowNearClip.top, shadowOff.top),
              "geometry closer to a local light than its Shadow Near Plane is clipped and casts no shadow");

        // ---- Soft-shadow penumbra smoothness ------------------------------
        // A point light just above a floating cube throws a wide penumbra onto
        // the slab below. With a shared low-count ray pattern that penumbra
        // collapses into a handful of concentric brightness bands; per-pixel
        // rotated sampling plus filtering/quantisation restores a smooth ramp.
        {
            SceneDocument penumbraDoc;
            const int slab = penumbraDoc.AddCubeObject(penumbraDoc.RootCollection());
            if (SceneObject* object = penumbraDoc.FindObject(slab)) {
                object->transform.position = {0.0f, 0.0f, -1.402307f};
                object->transform.scale = {8.7192f, 8.9544f, 1.68f};
                object->meshRenderers.front().materialFile.clear();
            }
            const int caster = penumbraDoc.AddCubeObject(penumbraDoc.RootCollection());
            if (SceneObject* object = penumbraDoc.FindObject(caster)) {
                object->transform.scale = {1.77f, 1.0f, 1.0f};
                object->meshRenderers.front().materialFile.clear();
            }
            const int key =
                penumbraDoc.AddLightObject(penumbraDoc.RootCollection(), SceneLightType::Point);
            if (SceneObject* object = penumbraDoc.FindObject(key)) {
                object->transform.position = {0.115598f, -0.227638f, 1.034399f};
                object->light->color = {1.0f, 0.956863f, 0.839216f};
                object->light->intensity = 1.0f;
                object->light->range = 10.0f;
                object->light->indirectMultiplier = 1.0f;
                object->light->shadowType = SceneShadowType::SoftShadows;
                object->light->shadowStrength = 1.0f;
                object->light->shadowBias = 0.05f;
                object->light->shadowNormalBias = 0.4f;
                object->light->shadowNearPlane = 0.2f;
            }
            const int secondKey =
                penumbraDoc.AddLightObject(penumbraDoc.RootCollection(), SceneLightType::Point);
            if (SceneObject* object = penumbraDoc.FindObject(secondKey)) {
                object->transform.position = {-1.184652f, -1.511382f, 0.871786f};
                object->light->color = {1.0f, 0.956863f, 0.839216f};
                object->light->intensity = 1.0f;
                object->light->range = 10.0f;
                object->light->indirectMultiplier = 1.0f;
                object->light->shadowType = SceneShadowType::SoftShadows;
                object->light->shadowStrength = 1.0f;
                object->light->shadowBias = 0.05f;
                object->light->shadowNormalBias = 0.4f;
                object->light->shadowNearPlane = 0.2f;
            }
            const std::filesystem::path penumbraPath = workRoot / "shadow-penumbra.iscene";
            bool penumbraValid = penumbraDoc.SaveToFile(penumbraPath);
            DrawList penumbraDraw;
            if (penumbraValid) {
                EditorWorkspace pw(fonts, workRoot);
                pw.SetViewport(1280.0f, 800.0f, 1.0f);
                pw.SetTheme(MakeTheme(true));
                const int pp = pw.OpenSceneEditor(penumbraPath);
                penumbraValid = pp >= 0;
                if (penumbraValid) {
                    pw.Draw(penumbraDraw);
                }
            }
            std::set<int> penumbraLevels;
            int penumbraSamples = 0;
            if (penumbraValid) {
                for (int x = 240; x < 740; ++x) {
                    Color sample{};
                    if (faceColorAt(penumbraDraw, {static_cast<float>(x) + 0.5f, 520.5f},
                                    sample)) {
                        ++penumbraSamples;
                        penumbraLevels.insert(static_cast<int>(std::lround(luma(sample))));
                    }
                }
            }
            check(penumbraValid && penumbraSamples == 500 && penumbraLevels.size() >= 24,
                  "a wide soft-shadow penumbra is a smooth brightness ramp, not a handful of banded rings");
        }
    }

    // -------------------------------------------------------------------
    // Edit Mode Extrude Region (E / left-column button) and customizable
    // Edit Mode / transform / Material Mode shortcuts.
    // -------------------------------------------------------------------
    {
        ShortcutManager defaults;
        check(defaults.Display(ShortcutAction::MeshEditExtrude) == "E" &&
                  defaults.Display(ShortcutAction::MeshEditToggle) == "Tab" &&
                  defaults.Display(ShortcutAction::MeshEditSelectVertex) == "1" &&
                  defaults.Display(ShortcutAction::MeshEditSelectEdge) == "2" &&
                  defaults.Display(ShortcutAction::MeshEditSelectFace) == "3" &&
                  defaults.Display(ShortcutAction::MeshEditSelectAll) == "A" &&
                  defaults.Display(ShortcutAction::MeshEditDeselectAll) == "Alt+A" &&
                  defaults.Display(ShortcutAction::MeshEditInvertSelection) == "Alt+I" &&
                  defaults.Display(ShortcutAction::MeshEditSubdivide) == "D" &&
                  defaults.Display(ShortcutAction::MeshEditDelete) == "X" &&
                  defaults.Display(ShortcutAction::MeshEditDeleteAlt) == "Delete",
              "Edit Mode shortcuts default to Blender-style keys with E for 挤出 and D for 细分");
        check(defaults.Display(ShortcutAction::SceneGrab) == "G" &&
                  defaults.Display(ShortcutAction::SceneRotate) == "R" &&
                  defaults.Display(ShortcutAction::SceneScale) == "S" &&
                  defaults.Display(ShortcutAction::SceneAxisX) == "X" &&
                  defaults.Display(ShortcutAction::SceneAxisY) == "Y" &&
                  defaults.Display(ShortcutAction::SceneAxisZ) == "Z" &&
                  defaults.Display(ShortcutAction::SceneResetViewHome) == "Home" &&
                  defaults.Display(ShortcutAction::MaterialAssign1) == "1" &&
                  defaults.Display(ShortcutAction::MaterialAssign9) == "9",
              "G/R/S, axis locks, Home reset and material assignment keys are registered shortcuts");
        check(ShortcutActionCategory(ShortcutAction::MeshEditExtrude) ==
                      ShortcutCategory::MeshEdit &&
                  ShortcutActionCategory(ShortcutAction::SceneGrab) ==
                      ShortcutCategory::Scene &&
                  ShortcutActionCategory(ShortcutAction::MaterialAssign1) ==
                      ShortcutCategory::Material &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::MeshEdit)) ==
                      "编辑模式" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditExtrude)) ==
                      "挤出" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditSubdivide)) ==
                      "细分" &&
                  ShortcutActionCategory(ShortcutAction::MeshEditSubdivide) ==
                      ShortcutCategory::MeshEdit,
              "挤出 and 细分 are listed under the 编辑模式 shortcut category");
        check(!ShortcutCategoriesConflict(ShortcutCategory::Outliner,
                                          ShortcutCategory::MeshEdit) &&
                  !ShortcutCategoriesConflict(ShortcutCategory::MeshEdit,
                                              ShortcutCategory::Material) &&
                  ShortcutCategoriesConflict(ShortcutCategory::Scene,
                                             ShortcutCategory::MeshEdit) &&
                  ShortcutCategoriesConflict(ShortcutCategory::Editor,
                                             ShortcutCategory::MeshEdit),
              "shortcut conflicts respect context: Edit / Material / Outliner share keys, Scene and Editor conflict");
    }

    if (fontOk) {
        ShortcutManager settingsShortcuts;
        const std::filesystem::path settingsPath = workRoot / L"extrude-settings.json";
        SettingsPage settings(fonts, settingsShortcuts, settingsPath);
        settings.SetViewport(1000.0f, 2800.0f, 1.0f);
        settings.SetTheme(MakeTheme(true));
        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 500.0f;
        idle.mouseY = 1000.0f;
        (void)settings.Update(idle);
        DrawList draw;
        settings.Draw(draw);
        const Rect extrudeButton =
            settings.ShortcutBindingRect(ShortcutAction::MeshEditExtrude);
        check(settings.CategoryHeaderRect(ShortcutCategory::MeshEdit).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Material).w > 0.0f &&
                  extrudeButton.w > 1.0f && extrudeButton.h > 1.0f &&
                  settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "E" &&
                  settings.ShortcutBindingRect(ShortcutAction::MeshEditSubdivide).w > 1.0f &&
                  settings.ShortcutText(ShortcutAction::MeshEditSubdivide) == "D",
              "个性设置 lists the 编辑模式 section with customizable 挤出 (E) and 细分 (D) buttons");
        auto clickSettings = [](SettingsPage& target, float x, float y, double time) {
            UiInput down;
            down.time = time;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };
        clickSettings(settings, extrudeButton.center().x, extrudeButton.center().y, 2.0);
        check(settings.CapturingAction() ==
                  static_cast<int>(ShortcutAction::MeshEditExtrude),
              "clicking the 挤出 shortcut button starts key capture");
        UiInput rebound;
        rebound.time = 2.1;
        rebound.keys = {GLFW_KEY_F6};
        (void)settings.Update(rebound);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "F6" &&
                  settings.CapturingAction() < 0,
              "capturing F6 rebinds 挤出");
        ShortcutManager persisted;
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::MeshEditExtrude) == "F6" &&
                  persisted.Display(ShortcutAction::MeshEditDelete) == "X" &&
                  persisted.Display(ShortcutAction::MaterialAssign9) == "9",
              "the custom 挤出 binding is persisted to shortcuts.json");
        clickSettings(settings, extrudeButton.center().x, extrudeButton.center().y, 2.2);
        UiInput conflict;
        conflict.time = 2.3;
        conflict.keys = {GLFW_KEY_G};
        (void)settings.Update(conflict);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "F6" &&
                  settings.CapturingAction() < 0,
              "binding 挤出 to G is rejected because G already moves geometry");
        const Rect restore = settings.RestoreDefaultsRect();
        clickSettings(settings, restore.center().x, restore.center().y, 2.4);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "E" &&
                  persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::MeshEditExtrude) == "E",
              "恢复默认 resets 挤出 back to E");
    }

    if (fontOk) {
        const std::filesystem::path extrudeScene = workRoot / L"extrude-tool.iscene";
        SceneDocument source;
        const int sourceCube = source.AddCubeObject(source.RootCollection());
        std::string componentError;
        (void)source.AddComponent(sourceCube, SceneComponentType::MeshRenderer,
                                  componentError);
        check(source.FindObject(sourceCube)->meshRenderers.size() == 2 &&
                  source.SaveToFile(extrudeScene),
              "the extrude test scene has two Mesh Renderers so material shortcuts can be checked");
        {
            SceneDocument wireDocument;
            const int wireCube = wireDocument.AddCubeObject(wireDocument.RootCollection());
            if (SceneObject* wireObject = wireDocument.FindObject(wireCube)) {
                const Vec3 created = wireObject->mesh->vertices[5];
                wireObject->mesh->vertices.push_back({created.x, created.y, created.z + 0.4f});
                wireObject->mesh->wireEdges.push_back({5, 8});
            }
            SceneDocument wireReloaded;
            const bool wireOk = wireReloaded.LoadFromJson(wireDocument.ToJson());
            const SceneObject* wireLoaded = wireReloaded.FindObject(wireCube);
            check(wireOk && wireLoaded && wireLoaded->mesh.has_value() &&
                      wireLoaded->mesh->polygons.size() == 6 &&
                      wireLoaded->mesh->vertices.size() == 9 &&
                      wireLoaded->mesh->wireEdges.size() == 1 &&
                      wireLoaded->mesh->wireEdges[0].a == 5 &&
                      wireLoaded->mesh->wireEdges[0].b == 8 &&
                      SceneMeshEdges(*wireLoaded->mesh).size() == 13,
                  "extruded wire edges are serialized to .iscene and restored together with polygon border edges");
        }
        ShortcutManager shortcuts;
        EditorWorkspace ws(fonts, workRoot);
        ws.SetShortcuts(&shortcuts);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(extrudeScene);
        UiInput idle;
        idle.time = 1100.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                if (c >= '0' && c <= '9') {
                    in.keys.push_back(GLFW_KEY_0 + (c - '0'));
                } else if (c == '.') {
                    in.keys.push_back(GLFW_KEY_PERIOD);
                } else if (c == '-') {
                    in.keys.push_back(GLFW_KEY_MINUS);
                }
            }
            (void)ws.Update(in);
        };
        auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) &&
                    ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体"), "extrude test: cube selected from the outliner");
        const int cubeId = ws.ActiveObjectId(panel);
        const std::string cubeName = ws.SceneObjectName(panel, cubeId);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId,
              "extrude test: Tab enters Edit Mode");
        const Rect extrudeButton = ws.SceneEditExtrudeButtonRect(panel);
        const Rect objectModeSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        check(extrudeButton.w > 1.0f && extrudeButton.h > 1.0f &&
                  extrudeButton.w <= 56.5f && extrudeButton.h <= 50.5f &&
                  extrudeButton.w >= 48.0f && extrudeButton.h >= 42.0f &&
                  extrudeButton.x <= objectModeSegment.x + 1.0f &&
                  extrudeButton.y >= objectModeSegment.bottom() + 5.0f,
              "编辑模式 shows a compact 挤出 tool (56x50 logical pixels instead of the oversized 72x64 button) in a column on the left edge below the mode capsule");
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace),
              "extrude test: the top cube face can be located");
        clickAt(topFace.x, topFace.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face,
              "extrude test: the top quad is selected in Face select");
        const SceneMesh baseMesh = ws.SceneObjectMesh(panel, cubeId);
        const int historyBase = ws.SceneHistoryIndex(panel);

        // ---- E on a face: topology + live numeric extrude along +Z --------
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        SceneMesh started = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  started.vertices.size() == 12 && started.polygons.size() == 10 &&
                  ws.SceneDirty(panel),
              "E starts Extrude on the selected face: 12 vertices and 10 polygons (new top face + 4 walls)");
        check(started.polygons[1] == std::vector<uint32_t>({8, 9, 10, 11}) &&
                  started.polygons[6] == std::vector<uint32_t>({4, 5, 9, 8}) &&
                  started.polygons[7] == std::vector<uint32_t>({5, 6, 10, 9}) &&
                  started.polygons[8] == std::vector<uint32_t>({6, 7, 11, 10}) &&
                  started.polygons[9] == std::vector<uint32_t>({7, 4, 8, 11}) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "extruding a cube face moves the face to new vertices, adds four outward-wound side quads and keeps only the new top selected");
        sendTyped("0.75");
        SceneMesh numeric = ws.SceneObjectMesh(panel, cubeId);
        bool numericOk = ws.SceneTransformModalNumericInput() &&
                         ws.SceneTransformModalNumericText() == "0.75" &&
                         numeric.vertices.size() == 12;
        for (size_t i = 4; i < 8 && numericOk; ++i) {
            numericOk = numeric.vertices[i].z == baseMesh.vertices[i].z &&
                        std::fabs(numeric.vertices[i + 4].x - baseMesh.vertices[i].x) < 0.0001f &&
                        std::fabs(numeric.vertices[i + 4].y - baseMesh.vertices[i].y) < 0.0001f &&
                        std::fabs(numeric.vertices[i + 4].z - (baseMesh.vertices[i].z + 0.75f)) <
                            0.0001f;
        }
        check(numericOk,
              "typing 0.75 extrudes the new top face 0.75 units along its +Z normal while the original ring stays put");
        {
            // The orange extrusion guide must be an opaque foreground overlay:
            // its triangles are emitted after the shaded surfaces, the
            // selected face tint and the selected orange wire, with a dark
            // casing underneath so it stays readable where it crosses a face.
            DrawList extrudeDraw;
            ws.Draw(extrudeDraw);
            const uint32_t guideColor = PackColor(Color{0xFF, 0x8C, 0x26, 255});
            const uint32_t casingColor = PackColor(Color{0x16, 0x12, 0x0E, 205});
            const uint32_t selectedWireColor = PackColor(Color{0xFF, 0x99, 0x2E, 255});
            const uint32_t selectedFillColor = PackColor(Color{0xFF, 0x99, 0x2E, 96});
            const std::vector<UiVertex>& vertices = extrudeDraw.Vertices();
            int guideTriangles = 0;
            int casingTriangles = 0;
            int selectedWireTriangles = 0;
            int selectedFillTriangles = 0;
            size_t firstGuideVertex = vertices.size();
            size_t lastCasingVertex = 0;
            size_t lastSelectedVertex = 0;
            double fillArea = 0.0;
            double fillCenterX = 0.0;
            double fillCenterY = 0.0;
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color == guideColor && b.color == guideColor &&
                    c.color == guideColor) {
                    ++guideTriangles;
                    firstGuideVertex = std::min(firstGuideVertex, i);
                } else if (a.color == casingColor && b.color == casingColor &&
                           c.color == casingColor) {
                    ++casingTriangles;
                    lastCasingVertex = std::max(lastCasingVertex, i + 3);
                } else if (a.color == selectedWireColor && b.color == selectedWireColor &&
                           c.color == selectedWireColor) {
                    ++selectedWireTriangles;
                    lastSelectedVertex = std::max(lastSelectedVertex, i + 3);
                } else if (a.color == selectedFillColor && b.color == selectedFillColor &&
                           c.color == selectedFillColor) {
                    ++selectedFillTriangles;
                    lastSelectedVertex = std::max(lastSelectedVertex, i + 3);
                    const double area = static_cast<double>(b.x - a.x) * (c.y - a.y) -
                                        static_cast<double>(c.x - a.x) * (b.y - a.y);
                    const double weight = std::fabs(area) * 0.5;
                    fillArea += weight;
                    fillCenterX += weight * static_cast<double>(a.x + b.x + c.x) / 3.0;
                    fillCenterY += weight * static_cast<double>(a.y + b.y + c.y) / 3.0;
                }
            }
            check(guideTriangles >= 4 && casingTriangles >= 4 &&
                      selectedWireTriangles > 0 && selectedFillTriangles > 0 &&
                      lastCasingVertex <= firstGuideVertex &&
                      firstGuideVertex >= lastSelectedVertex,
                  "the extrusion guide is an opaque orange overlay emitted after the selected face fill and wire (with its dark casing underneath), so it stays in front where it overlaps the cube faces");
            Vec2 movedTop{};
            const bool movedProjected =
                ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, movedTop);
            const double fillCentroidX = fillArea > 0.0 ? fillCenterX / fillArea : 0.0;
            const double fillCentroidY = fillArea > 0.0 ? fillCenterY / fillArea : 0.0;
            const double fillOffset =
                std::hypot(fillCentroidX - static_cast<double>(movedTop.x),
                           fillCentroidY - static_cast<double>(movedTop.y));
            const double movedDistance =
                std::hypot(static_cast<double>(movedTop.x - topFace.x),
                           static_cast<double>(movedTop.y - topFace.y));
            check(movedProjected && fillArea > 1.0 && movedDistance > 3.0 && fillOffset < 3.0,
                  "the cached depth-tested face fill follows the extruded top face to its new position instead of reusing stale geometry");
        }
        sendKeys({GLFW_KEY_ENTER});
        const SceneMeshRenderer rendererAfterExtrude =
            ws.SceneObjectMeshRendererAt(panel, cubeId, 0);
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBase + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面" &&
                  rendererAfterExtrude.faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}),
              "Enter confirms the extrude, records 挤出面 and gives the wall faces to the extruded face's renderer");

        // ---- Esc cancels both the movement and the topology change --------
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && !ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 6 &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "Ctrl+Z undoes the whole extrude, restoring vertices, polygons, renderer ownership and the face selection");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 10 &&
                  ws.SceneDirty(panel),
              "Ctrl+Y redoes the extrude");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendKeys({GLFW_KEY_X});
        sendTyped("0.5");
        const SceneMesh axisPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                  std::fabs(axisPreview.vertices[8].x - (baseMesh.vertices[4].x + 0.5f)) <
                      0.0001f &&
                  std::fabs(axisPreview.vertices[8].z - baseMesh.vertices[4].z) < 0.0001f,
              "X after E locks extrusion to the world X axis instead of the face normal");
        sendKeys({GLFW_KEY_ESCAPE});
        const SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        bool cancelExact = cancelled.vertices.size() == 8 && cancelled.polygons.size() == 6 &&
                           cancelled.wireEdges.empty();
        for (size_t i = 0; i < cancelled.vertices.size() && cancelExact; ++i) {
            cancelExact = cancelled.vertices[i].x == baseMesh.vertices[i].x &&
                          cancelled.vertices[i].y == baseMesh.vertices[i].y &&
                          cancelled.vertices[i].z == baseMesh.vertices[i].z;
        }
        check(!ws.SceneTransformModalActive() && cancelExact && !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBase &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5}),
              "Esc during an axis-locked extrude restores the exact original mesh, renderer lists and dirty state");

        // ---- Edge extrude: one selected polygon edge grows a quad ---------
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_A}, false, false, true);
        const SceneMesh edgeBase = ws.SceneObjectMesh(panel, cubeId);
        const std::vector<SceneMeshEdge> baseEdges = SceneMeshEdges(edgeBase);
        int topFrontEdge = -1;
        for (size_t i = 0; i < baseEdges.size(); ++i) {
            if (baseEdges[i].a == 4 && baseEdges[i].b == 5) {
                topFrontEdge = static_cast<int>(i);
                break;
            }
        }
        Vec2 edgePoint{};
        const bool edgeLocated =
            topFrontEdge >= 0 &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, topFrontEdge,
                                              edgePoint);
        if (edgeLocated) {
            clickAt(edgePoint.x, edgePoint.y);
        }
        check(edgeLocated && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge,
              "extrude test: a single top-front edge is selected in Edge select");
        moveTo(edgePoint.x, edgePoint.y);
        sendKeys({GLFW_KEY_E});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 10 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 7,
              "E on an edge duplicates its two vertices and grows one new quad");
        sendTyped("0.5");
        const SceneMesh edgePreview = ws.SceneObjectMesh(panel, cubeId);
        check(std::fabs(edgePreview.vertices[8].x + 0.5f) < 0.0001f &&
                  std::fabs(edgePreview.vertices[8].z - 1.0f) < 0.0001f &&
                  std::fabs(edgePreview.vertices[9].z - 1.0f) < 0.0001f &&
                  edgePreview.polygons[6] == std::vector<uint32_t>({4, 5, 9, 8}),
              "edge extrude moves the duplicated edge outward along the adjacent face normal and forms a proper quad");
        sendKeys({GLFW_KEY_ENTER});
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出边" &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5, 6}),
              "Enter commits 挤出边 and assigns the new face");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undoing edge extrude restores the cube");

        // ---- Vertex extrude: wire edges connecting old and new corners ----
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_A}, false, false, true);
        Vec2 vertex5{};
        const bool vertexLocated =
            ws.SceneMeshVertexScreenPosition(panel, cubeId, 5, vertex5);
        if (vertexLocated) {
            clickAt(vertex5.x, vertex5.y);
        }
        check(vertexLocated && ws.SceneMeshEditSelectionMode(panel) ==
                                   SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5),
              "extrude test: one cube corner is selected in Vertex select");
        moveTo(vertex5.x, vertex5.y);
        sendKeys({GLFW_KEY_E});
        SceneMesh vertexStarted = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  vertexStarted.vertices.size() == 9 && vertexStarted.polygons.size() == 6 &&
                  vertexStarted.wireEdges.size() == 1 && vertexStarted.wireEdges[0].a == 5 &&
                  vertexStarted.wireEdges[0].b == 8 && SceneMeshEdges(vertexStarted).size() == 13,
              "E on a single vertex creates a wire edge to a duplicated vertex without adding faces");
        sendTyped("0.4");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh vertexDone = ws.SceneObjectMesh(panel, cubeId);
        const Vec3 vertexDelta =
            vertexDone.vertices.size() == 9
                ? Vec3{vertexDone.vertices[8].x - vertexDone.vertices[5].x,
                       vertexDone.vertices[8].y - vertexDone.vertices[5].y,
                       vertexDone.vertices[8].z - vertexDone.vertices[5].z}
                : Vec3{};
        const float vertexDistance =
            std::sqrt(vertexDelta.x * vertexDelta.x + vertexDelta.y * vertexDelta.y +
                      vertexDelta.z * vertexDelta.z);
        check(std::fabs(vertexDistance - 0.4f) < 0.0002f && vertexDelta.x > 0.0f &&
                  vertexDelta.y < 0.0f && vertexDelta.z > 0.0f &&
                  ws.SceneMeshEditVertexSelected(panel, 8) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出顶点",
              "vertex extrude moves the new corner 0.4 along the averaged outward vertex normal, keeps it selected and records 挤出顶点");

        // ---- Persistence: wire edges survive saving and reopening ---------
        sendKeys({GLFW_KEY_Z}, true, false, false);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_3});
        clickAt(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendTyped("0.25");
        sendKeys({GLFW_KEY_ENTER});
        sendKeys({GLFW_KEY_S}, true, false, false);
        SceneDocument reloaded;
        const SceneObject* reloadedCube =
            reloaded.LoadFromFile(extrudeScene)
                ? reloaded.FindObject(cubeId)
                : nullptr;
        check(reloadedCube && reloadedCube->mesh.has_value() &&
                  reloadedCube->mesh->vertices.size() == 12 &&
                  reloadedCube->mesh->polygons.size() == 10 &&
                  std::fabs(reloadedCube->mesh->vertices[8].z - 0.75f) < 0.0001f &&
                  reloadedCube->meshRenderers.size() == 2 &&
                  reloadedCube->meshRenderers[0].faces.size() == 10,
              "extruded geometry and renderer ownership are saved to the .iscene and reload");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) &&
                  ws.SceneEditExtrudeButtonRect(panel).w <= 0.0f,
              "the left-column 挤出 button is only shown in Edit Mode");

        // ---- Left-column button works independently of the E shortcut ----
        clickOutliner(cubeName);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        clickAt(topFace.x, topFace.y);
        clickAt(ws.SceneEditExtrudeButtonRect(panel).center().x,
                ws.SceneEditExtrudeButtonRect(panel).center().y);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12,
              "clicking the left-column 挤出 button starts the same extrude tool as E");
        sendTyped("0.25");
        sendKeys({GLFW_KEY_ENTER});
        check(std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 0.75f) < 0.0001f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面",
              "the button-driven extrude supports numeric distance input and commits one history entry");
        sendKeys({GLFW_KEY_Z}, true, false, false);

        // ---- Rebind E -> F6 and G -> F7: old keys stop, new keys act ------
        KeyBinding f6;
        f6.key = GLFW_KEY_F6;
        KeyBinding f7;
        f7.key = GLFW_KEY_F7;
        shortcuts.SetBinding(ShortcutAction::MeshEditExtrude, f6);
        shortcuts.SetBinding(ShortcutAction::SceneGrab, f7);
        sendKeys({GLFW_KEY_E});
        check(!ws.SceneTransformModalActive() &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8,
              "after rebinding, the old E key no longer extrudes");
        sendKeys({GLFW_KEY_G});
        check(!ws.SceneTransformModalActive(),
              "after rebinding 移动, the old G key no longer starts a grab");
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_F6});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12,
              "the custom extrude key (F6) starts Extrude immediately");
        sendTyped("0.5");
        sendKeys({GLFW_KEY_ENTER});
        check(std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 1.0f) < 0.0001f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面",
              "the custom extrude key confirms 挤出面 with the typed distance");
        sendKeys({GLFW_KEY_F7});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab,
              "the custom 移动 key (F7) starts Grab on the edited mesh");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.SceneTransformModalActive() &&
                  std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 1.0f) < 0.0001f,
              "Esc cancels the custom-key grab without touching the extruded geometry");

        // ---- Material assignment shortcut is live from ShortcutManager ----
        KeyBinding f8;
        f8.key = GLFW_KEY_F8;
        shortcuts.SetBinding(ShortcutAction::MaterialAssign2, f8);
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        check(ws.SceneMaterialModeActive(panel), "extrude test: entered 材质设置");
        Vec2 materialTop{};
        const bool materialTopLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1,
                                              materialTop);
        if (materialTopLocated) {
            clickAt(materialTop.x, materialTop.y);
        }
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 && materialTopLocated,
              "extrude test: the extruded top face is selected for material assignment");
        sendKeys({GLFW_KEY_2});
        check(ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 10 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.empty(),
              "after rebinding material 2, the old 2 key no longer assigns faces");
        sendKeys({GLFW_KEY_F8});
        check(ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：材质 2",
              "the custom material shortcut (F8) assigns the selected new top face to Mesh Renderer 2");
    }

    // -------------------------------------------------------------------
    // Edit Mode Subdivide (D / button below Extrude): face, edge and vertex
    // modes, live cut count, selection ownership, UV / renderer inheritance,
    // cancel / apply / undo and the customizable shortcut.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path subdivideScene = workRoot / L"subdivide-tool.iscene";
        SceneDocument subdivideDoc;
        const int subdivideCube = subdivideDoc.AddCubeObject(subdivideDoc.RootCollection());
        bool subdivideSceneSaved = false;
        if (SceneObject* cube = subdivideDoc.FindObject(subdivideCube);
            cube && cube->mesh.has_value() && !cube->meshRenderers.empty()) {
            SceneMeshRenderer topRenderer = cube->meshRenderers.front();
            topRenderer.id = "顶部";
            topRenderer.faces = {1};
            cube->meshRenderers.front().faces = {0, 2, 3, 4, 5};
            cube->meshRenderers.push_back(std::move(topRenderer));
            subdivideSceneSaved = subdivideDoc.SaveToFile(subdivideScene);
        }
        check(subdivideSceneSaved,
              "subdivide test: cube scene has separate top-face and body Mesh Renderers");

        ShortcutManager subdivideShortcuts;
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        ws.SetShortcuts(&subdivideShortcuts);
        const int panel = ws.OpenSceneEditor(subdivideScene);
        UiInput idle;
        idle.time = 1700.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        double time = 1700.0;
        const auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        const auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        const auto clickAt = [&](float x, float y, bool shift = false) {
            moveTo(x, y);
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.shift = shift;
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
        const auto sendKeys = [&](std::vector<int> keys, bool ctrl = false,
                                  bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        const auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) &&
                    ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体"),
              "subdivide test: cube selected from the outliner");
        const int cubeId = ws.ActiveObjectId(panel);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel),
              "subdivide test: Tab enters Edit Mode");
        const Rect extrudeButton = ws.SceneEditExtrudeButtonRect(panel);
        const Rect subdivideButton = ws.SceneEditSubdivideButtonRect(panel);
        check(subdivideButton.w > 1.0f && subdivideButton.h > 1.0f &&
                  std::fabs(subdivideButton.x - extrudeButton.x) < 0.01f &&
                  std::fabs(subdivideButton.w - extrudeButton.w) < 0.01f &&
                  std::fabs(subdivideButton.h - extrudeButton.h) < 0.01f &&
                  subdivideButton.y >= extrudeButton.bottom() + 5.0f,
              "细分 sits directly below 挤出 in the Edit Mode tool column with the same compact size");
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        const bool topLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topLocated) {
            clickAt(topFace.x, topFace.y);
        }
        check(topLocated && ws.SceneMeshEditSelectedCount(panel) == 1,
              "subdivide test: the cube's top face is selected");
        const SceneMesh baseMesh = ws.SceneObjectMesh(panel, cubeId);
        const int baseHistory = ws.SceneHistoryIndex(panel);

        // ---- Face mode: bottom numeric bar, cancel and apply ----------------
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_D});
        SceneMesh preview1 = ws.SceneObjectMesh(panel, cubeId);
        const Rect viewport = ws.SceneMeshViewportRect(panel);
        Rect bar = ws.SceneSubdivideBarRect();
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 1 &&
                  ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneSubdivideNumericField().empty() &&
                  preview1.vertices.size() == 13 && preview1.polygons.size() == 9 &&
                  ws.SceneMeshEditSelectedCount(panel) == 4 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 4 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 5 &&
                  ws.SceneHistoryIndex(panel) == baseHistory && ws.SceneDirty(panel),
              "D previews a one-cut face subdivide: 13 vertices, 9 polygons, four selected top quads, inherited renderers and no history entry yet");
        check(bar.w > 1.0f && bar.h > 1.0f && bar.x >= viewport.x &&
                  bar.right() <= viewport.right() + 0.01f && bar.y >= viewport.y &&
                  bar.bottom() <= viewport.bottom() + 0.01f &&
                  bar.y > viewport.y + viewport.h * 0.7f &&
                  SceneMeshHasValidUVs(preview1),
              "the Subdivide cut count lives in a compact bar along the bottom of the viewport, like the G/R/S numeric HUD, with no floating operator panel");
        sendKeys({GLFW_KEY_UP});
        SceneMesh preview2 = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneSubdivideCuts() == 2 && ws.SceneSubdivideTypedCuts().empty() &&
                  preview2.vertices.size() == 20 && preview2.polygons.size() == 14 &&
                  ws.SceneMeshEditSelectedCount(panel) == 9 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 9 &&
                  SceneMeshHasValidUVs(preview2),
              "raising 切割次数 to 2 live-previews a 3x3 top grid (20 vertices, 14 polygons, 9 selected quads)");
        sendKeys({GLFW_KEY_DOWN});
        check(ws.SceneSubdivideCuts() == 1 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 13,
              "the Down key steps the live cut count back down");
        // Multi-digit cut counts are typed as one number (no ten-cut ceiling),
        // and Backspace edits that number instead of resetting the preview.
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideCuts() == 1 && ws.SceneSubdivideTypedCuts() == "1" &&
                  ws.SceneSubdivideNumericField() == "[1|]" &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 13,
              "D then 1, 2, Backspace edits the cut number in the bottom bar: 12 becomes 1 and rebuilds its preview");
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 1 &&
                  ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneSubdivideNumericField().empty(),
              "Backspace at the start of an empty cut-number field leaves the live preview active");
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_2});
        const SceneMesh preview12 = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneSubdivideCuts() == 12 && ws.SceneSubdivideTypedCuts() == "12" &&
                  ws.SceneSubdivideNumericField() == "[12|]" &&
                  preview12.vertices.size() == 200 && preview12.polygons.size() == 174 &&
                  ws.SceneMeshEditSelectedCount(panel) == 169 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 169 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 5,
              "typing 12 after D appends both digits in the bottom bar, previews a 13x13 top grid without a ten-cut cap, and shows [12|]");
        sendKeys({GLFW_KEY_BACKSPACE});
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideCuts() == 1 && ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 13,
              "backspacing the multi-digit cut count returns to one cut without cancelling the operator");
        // Left / Right / Home / End / Delete edit the digits at the caret, just
        // like the G / R / S numeric field; the preview follows every edit.
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_LEFT});
        sendKeys({GLFW_KEY_1});
        check(ws.SceneSubdivideCuts() == 12 && ws.SceneSubdivideTypedCuts() == "12" &&
                  ws.SceneSubdivideNumericCursor() == 1 &&
                  ws.SceneSubdivideNumericField() == "[1|2]",
              "Left moves the caret into the typed count and the next digit is inserted there (12 becomes 1|2)");
        sendKeys({GLFW_KEY_HOME});
        sendKeys({GLFW_KEY_DELETE});
        check(ws.SceneSubdivideCuts() == 2 && ws.SceneSubdivideTypedCuts() == "2" &&
                  ws.SceneSubdivideNumericCursor() == 0 &&
                  ws.SceneSubdivideNumericField() == "[|2]",
              "Home + Delete removes the digit after the caret and previews the remaining two-cut grid");
        sendKeys({GLFW_KEY_END});
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 2 &&
                  ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneSubdivideNumericField().empty(),
              "deleting the last typed digit leaves the live preview at its last valid count");
        // The wheel over the edit viewport also steps the cut count.
        UiInput wheel;
        wheel.time = advance();
        wheel.mouseX = topFace.x;
        wheel.mouseY = topFace.y;
        wheel.scrollY = 1.0f;
        (void)ws.Update(wheel);
        check(ws.SceneSubdivideCuts() == 3 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 29,
              "the mouse wheel over the viewport raises the live cut count without opening a panel");
        sendKeys({GLFW_KEY_DOWN});
        check(ws.SceneSubdivideCuts() == 2, "Down steps the count back to two cuts");
        sendKeys({GLFW_KEY_ESCAPE});
        SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        check(!ws.SceneSubdivideActive() && cancelled.vertices.size() == 8 &&
                  cancelled.polygons.size() == 6 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 2, 3, 4, 5}) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneHistoryIndex(panel) == baseHistory && !ws.SceneDirty(panel) &&
                  ws.SceneSubdivideBarRect().w <= 0.0f,
              "Esc cancels Subdivide, hides the bottom bar and restores the mesh, renderer face lists, selection, history and clean state exactly");
        sendKeys({GLFW_KEY_D});
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 2,
              "reopening Subdivide remembers the last chosen cut count");
        // A plain left click inside the viewport confirms the modal operator,
        // exactly like the G/R/S HUD; no floating Apply button is needed.
        clickAt(topFace.x, topFace.y);
        SceneMesh committed = ws.SceneObjectMesh(panel, cubeId);
        check(!ws.SceneSubdivideActive() && committed.vertices.size() == 20 &&
                  committed.polygons.size() == 14 &&
                  ws.SceneMeshEditSelectedCount(panel) == 9 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 9 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 5 &&
                  ws.SceneHistoryIndex(panel) == baseHistory + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "细分 2 刀" &&
                  SceneMeshHasValidUVs(committed),
              "a viewport click commits the selected cut count as one 细分 2 刀 history entry and keeps top-face material ownership");
        check(SceneMeshBoundaryEdgeCount(committed) == 0 &&
                  committed.polygons[1].size() == 4 &&
                  committed.polygons[10].size() == 6,
              "full quads become quads while adjacent unselected side faces stay watertight as n-gons");
        check(ws.UndoSceneHistory(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.RedoSceneHistory(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 20,
              "the committed subdivide can be undone and redone like any other scene edit");

        // ---- Edge mode: one border edge becomes a pentagon boundary ---------
        EditorWorkspace edgeWs(fonts, workRoot);
        edgeWs.SetViewport(1280.0f, 800.0f, 1.0f);
        edgeWs.SetTheme(MakeTheme(true));
        ShortcutManager edgeShortcuts;
        edgeWs.SetShortcuts(&edgeShortcuts);
        const int edgePanel = edgeWs.OpenSceneEditor(subdivideScene);
        UiInput edgeIdle;
        edgeIdle.time = 1800.0;
        edgeIdle.mouseX = 640.0f;
        edgeIdle.mouseY = 400.0f;
        (void)edgeWs.Update(edgeIdle);
        double edgeTime = 1800.0;
        const auto edgeMove = [&](float x, float y) {
            UiInput hover;
            hover.time = edgeTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)edgeWs.Update(hover);
        };
        const auto edgeClick = [&](float x, float y) {
            edgeMove(x, y);
            UiInput down;
            down.time = edgeTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)edgeWs.Update(down);
            UiInput up = down;
            up.time = edgeTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)edgeWs.Update(up);
        };
        const auto edgeKeys = [&](std::vector<int> keys, bool alt = false) {
            UiInput in;
            in.time = edgeTime += 0.05;
            in.mouseX = edgeIdle.mouseX;
            in.mouseY = edgeIdle.mouseY;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)edgeWs.Update(in);
        };
        for (int i = 0; i < edgeWs.OutlinerRowCount(edgePanel); ++i) {
            if (!edgeWs.OutlinerRowIsCollection(edgePanel, i) &&
                edgeWs.OutlinerRowName(edgePanel, i) == "正方体") {
                const Rect row = edgeWs.OutlinerRowRect(edgePanel, i);
                edgeClick(row.center().x, row.center().y);
                break;
            }
        }
        const int edgeCube = edgeWs.ActiveObjectId(edgePanel);
        const Rect edgePanelRect = edgeWs.PanelRect(edgePanel);
        edgeMove(edgePanelRect.x + edgePanelRect.w * 0.27f, edgePanelRect.y + 280.0f);
        edgeKeys({GLFW_KEY_TAB});
        edgeKeys({GLFW_KEY_2});
        edgeKeys({GLFW_KEY_A}, true);
        const std::vector<SceneMeshEdge> baseEdges = SceneMeshEdges(baseMesh);
        int topEdgeIndex = -1;
        for (size_t i = 0; i < baseEdges.size(); ++i) {
            if ((baseEdges[i].a == 4 && baseEdges[i].b == 5) ||
                (baseEdges[i].a == 5 && baseEdges[i].b == 4)) {
                topEdgeIndex = static_cast<int>(i);
                break;
            }
        }
        Vec2 topEdgePos{};
        const bool topEdgeLocated =
            topEdgeIndex >= 0 &&
            edgeWs.SceneMeshElementScreenPosition(edgePanel, SceneMeshSelectMode::Edge,
                                                  topEdgeIndex, topEdgePos);
        if (topEdgeLocated) {
            edgeClick(topEdgePos.x, topEdgePos.y);
        }
        const int edgeBaseHistory = edgeWs.SceneHistoryIndex(edgePanel);
        check(topEdgeLocated && edgeWs.SceneMeshEditSelectedCount(edgePanel) == 1 &&
                  edgeWs.SceneMeshEditSelectionMode(edgePanel) == SceneMeshSelectMode::Edge,
              "edge test: one top border edge is selected in Edge select");
        edgeMove(topEdgePos.x, topEdgePos.y);
        edgeKeys({GLFW_KEY_D});
        check(edgeWs.SceneSubdivideActive() && edgeWs.SceneSubdivideCuts() == 1 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 9 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).polygons.size() == 6 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 2 &&
                  edgeWs.SceneHistoryIndex(edgePanel) == edgeBaseHistory,
              "D in Edge select splits the selected border edge and keeps both new segments selected");
        edgeKeys({GLFW_KEY_UP});
        check(edgeWs.SceneSubdivideCuts() == 2 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 10 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 3,
              "a two-cut edge preview adds two vertices and three selected segments, reshaping the adjacent faces as n-gons");
        edgeKeys({GLFW_KEY_ESCAPE});
        check(!edgeWs.SceneSubdivideActive() &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 8 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 1 &&
                  edgeWs.SceneHistoryIndex(edgePanel) == edgeBaseHistory,
              "cancelling the edge preview restores the original edge selection and topology");
        edgeKeys({GLFW_KEY_D});
        edgeKeys({GLFW_KEY_DOWN});
        edgeKeys({GLFW_KEY_ENTER});
        check(edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 9 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).polygons.size() == 6 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 2 &&
                  edgeWs.SceneHistoryLabelAt(edgePanel,
                                             edgeWs.SceneHistoryIndex(edgePanel)) == "细分" &&
                  edgeWs.SceneObjectMeshRendererAt(edgePanel, edgeCube, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  SceneMeshHasValidUVs(edgeWs.SceneObjectMesh(edgePanel, edgeCube)),
              "Enter commits a one-cut edge subdivide, keeping the adjacent top/side ownership and valid UVs");

        // ---- Vertex mode: two selected endpoints, then the whole mesh --------
        EditorWorkspace vertexWs(fonts, workRoot);
        vertexWs.SetViewport(1280.0f, 800.0f, 1.0f);
        vertexWs.SetTheme(MakeTheme(true));
        ShortcutManager vertexShortcuts;
        vertexWs.SetShortcuts(&vertexShortcuts);
        const int vertexPanel = vertexWs.OpenSceneEditor(subdivideScene);
        UiInput vertexIdle;
        vertexIdle.time = 1900.0;
        vertexIdle.mouseX = 640.0f;
        vertexIdle.mouseY = 400.0f;
        (void)vertexWs.Update(vertexIdle);
        double vertexTime = 1900.0;
        const auto vertexMove = [&](float x, float y) {
            UiInput hover;
            hover.time = vertexTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)vertexWs.Update(hover);
        };
        const auto vertexClick = [&](float x, float y, bool shift = false) {
            vertexMove(x, y);
            UiInput down;
            down.time = vertexTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.shift = shift;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)vertexWs.Update(down);
            UiInput up = down;
            up.time = vertexTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)vertexWs.Update(up);
        };
        const auto vertexKeys = [&](std::vector<int> keys, bool alt = false) {
            UiInput in;
            in.time = vertexTime += 0.05;
            in.mouseX = vertexIdle.mouseX;
            in.mouseY = vertexIdle.mouseY;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)vertexWs.Update(in);
        };
        for (int i = 0; i < vertexWs.OutlinerRowCount(vertexPanel); ++i) {
            if (!vertexWs.OutlinerRowIsCollection(vertexPanel, i) &&
                vertexWs.OutlinerRowName(vertexPanel, i) == "正方体") {
                const Rect row = vertexWs.OutlinerRowRect(vertexPanel, i);
                vertexClick(row.center().x, row.center().y);
                break;
            }
        }
        const int vertexCube = vertexWs.ActiveObjectId(vertexPanel);
        const Rect vertexPanelRect = vertexWs.PanelRect(vertexPanel);
        vertexMove(vertexPanelRect.x + vertexPanelRect.w * 0.27f,
                   vertexPanelRect.y + 280.0f);
        vertexKeys({GLFW_KEY_TAB});
        vertexKeys({GLFW_KEY_1});
        vertexKeys({GLFW_KEY_A}, true);
        Vec2 vertex4{}, vertex5{};
        const bool verticesLocated =
            vertexWs.SceneMeshVertexScreenPosition(vertexPanel, vertexCube, 4, vertex4) &&
            vertexWs.SceneMeshVertexScreenPosition(vertexPanel, vertexCube, 5, vertex5);
        if (verticesLocated) {
            vertexClick(vertex4.x, vertex4.y);
        }
        const int vertexBaseHistory = vertexWs.SceneHistoryIndex(vertexPanel);
        vertexMove(vertexPanelRect.x + vertexPanelRect.w * 0.27f,
                   vertexPanelRect.y + 280.0f);
        vertexKeys({GLFW_KEY_D});
        check(verticesLocated && !vertexWs.SceneSubdivideActive() &&
                  vertexWs.SceneObjectMesh(vertexPanel, vertexCube).vertices.size() == 8 &&
                  vertexWs.SceneHistoryIndex(vertexPanel) == vertexBaseHistory,
              "Vertex select: D on a single selected vertex is a harmless no-op because no complete edge is selected");
        if (verticesLocated) {
            vertexClick(vertex5.x, vertex5.y, true);
        }
        vertexMove(vertex4.x, vertex4.y);
        vertexKeys({GLFW_KEY_D});
        check(vertexWs.SceneSubdivideActive() &&
                  vertexWs.SceneMeshEditSelectedCount(vertexPanel) == 3 &&
                  vertexWs.SceneObjectMesh(vertexPanel, vertexCube).vertices.size() == 9 &&
                  vertexWs.SceneObjectMesh(vertexPanel, vertexCube).polygons.size() == 6,
              "Vertex select: selecting both endpoints then D subdivides their edge and keeps originals plus the new vertex selected");
        vertexKeys({GLFW_KEY_ENTER});
        check(!vertexWs.SceneSubdivideActive() &&
                  vertexWs.SceneMeshEditSelectionMode(vertexPanel) ==
                      SceneMeshSelectMode::Vertex &&
                  vertexWs.SceneMeshEditSelectedCount(vertexPanel) == 3 &&
                  vertexWs.SceneHistoryLabelAt(vertexPanel,
                                               vertexWs.SceneHistoryIndex(vertexPanel)) ==
                      "细分",
              "Enter commits the vertex-mode subdivide with the new vertex still selected");
        vertexWs.UndoSceneHistory(vertexPanel);
        vertexKeys({GLFW_KEY_A});
        vertexKeys({GLFW_KEY_D});
        vertexKeys({GLFW_KEY_3});
        vertexKeys({GLFW_KEY_ENTER});
        SceneMesh fullGrid = vertexWs.SceneObjectMesh(vertexPanel, vertexCube);
        bool gridInsideCube = fullGrid.vertices.size() == 98;
        for (const Vec3& v : fullGrid.vertices) {
            gridInsideCube = gridInsideCube && v.x >= -0.5001f && v.x <= 0.5001f &&
                             v.y >= -0.5001f && v.y <= 0.5001f && v.z >= -0.5001f &&
                             v.z <= 0.5001f;
        }
        check(gridInsideCube && fullGrid.polygons.size() == 96 &&
                  vertexWs.SceneMeshEditSelectedCount(vertexPanel) == 44 &&
                  vertexWs.SceneObjectMeshRendererAt(vertexPanel, vertexCube, 0).faces.size() ==
                      80 &&
                  vertexWs.SceneObjectMeshRendererAt(vertexPanel, vertexCube, 1).faces.size() ==
                      16 &&
                  vertexWs.SceneHistoryLabelAt(vertexPanel,
                                               vertexWs.SceneHistoryIndex(vertexPanel)) ==
                      "细分 3 刀" &&
                  SceneMeshHasValidUVs(fullGrid),
              "Vertex select + A + D + 3 cuts turns the whole cube into a 4x4 grid per face (98 vertices, 96 quads, split 80/16 across the inherited renderers)");

        // ---- Custom shortcut: D is only the default, never hard-coded --------
        vertexKeys({GLFW_KEY_ESCAPE});
        KeyBinding f10;
        f10.key = GLFW_KEY_F10;
        vertexShortcuts.SetBinding(ShortcutAction::MeshEditSubdivide, f10);
        vertexMove(vertexPanelRect.x + vertexPanelRect.w * 0.27f,
                   vertexPanelRect.y + 280.0f);
        vertexKeys({GLFW_KEY_D});
        check(!vertexWs.SceneSubdivideActive(),
              "after rebinding 细分 away from D, the old D key no longer opens the operator panel");
        vertexKeys({GLFW_KEY_F10});
        check(vertexWs.SceneSubdivideActive(),
              "the custom 细分 shortcut (F10) opens the same Subdivide operator panel");
        vertexKeys({GLFW_KEY_ESCAPE});
        vertexShortcuts.ResetDefaults();
        vertexKeys({GLFW_KEY_D});
        check(vertexWs.SceneSubdivideActive(),
              "恢复默认 brings D back as the live 细分 shortcut");
        vertexKeys({GLFW_KEY_ESCAPE});

        // ---- Fully selected triangle and pentagon topologies ----------------
        const auto runShapeSubdivide = [&](const wchar_t* fileName, const SceneMesh& shape,
                                           int cuts, int expectedVertices,
                                           int expectedPolygons, int expectedQuads,
                                           int expectedBoundary,
                                           int pickedFace,
                                           const std::string& description) {
            const std::filesystem::path shapePath = workRoot / fileName;
            SceneDocument shapeDoc;
            const int shapeObject = shapeDoc.AddCubeObject(shapeDoc.RootCollection());
            bool shapeSaved = false;
            if (SceneObject* object = shapeDoc.FindObject(shapeObject);
                object && object->mesh.has_value() && !object->meshRenderers.empty()) {
                object->mesh = shape;
                object->meshRenderers.front().faces = {0};
                shapeSaved = shapeDoc.SaveToFile(shapePath);
            }
            EditorWorkspace shapeWs(fonts, workRoot);
            shapeWs.SetViewport(1280.0f, 800.0f, 1.0f);
            shapeWs.SetTheme(MakeTheme(true));
            ShortcutManager shapeShortcuts;
            shapeWs.SetShortcuts(&shapeShortcuts);
            const int shapePanel = shapeWs.OpenSceneEditor(shapePath);
            UiInput shapeIdle;
            shapeIdle.time = 2000.0;
            shapeIdle.mouseX = 640.0f;
            shapeIdle.mouseY = 400.0f;
            (void)shapeWs.Update(shapeIdle);
            double shapeTime = 2000.0;
            const auto shapeClick = [&](float x, float y) {
                UiInput down;
                down.time = shapeTime += 0.05;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)shapeWs.Update(down);
                UiInput up = down;
                up.time = shapeTime += 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)shapeWs.Update(up);
            };
            const auto shapeKeys = [&](std::vector<int> keys, bool alt = false) {
                UiInput in;
                in.time = shapeTime += 0.05;
                in.mouseX = shapeIdle.mouseX;
                in.mouseY = shapeIdle.mouseY;
                in.alt = alt;
                in.keys = std::move(keys);
                (void)shapeWs.Update(in);
            };
            for (int i = 0; i < shapeWs.OutlinerRowCount(shapePanel); ++i) {
                if (!shapeWs.OutlinerRowIsCollection(shapePanel, i) &&
                    shapeWs.OutlinerRowName(shapePanel, i) == "正方体") {
                    const Rect row = shapeWs.OutlinerRowRect(shapePanel, i);
                    shapeClick(row.center().x, row.center().y);
                    break;
                }
            }
            const int shapeId = shapeWs.ActiveObjectId(shapePanel);
            const Rect shapePanelRect = shapeWs.PanelRect(shapePanel);
            shapeIdle.mouseX = shapePanelRect.x + shapePanelRect.w * 0.30f;
            shapeIdle.mouseY = shapePanelRect.y + 300.0f;
            UiInput hover;
            hover.time = shapeTime += 0.05;
            hover.mouseX = shapeIdle.mouseX;
            hover.mouseY = shapeIdle.mouseY;
            (void)shapeWs.Update(hover);
            shapeKeys({GLFW_KEY_TAB});
            bool pickedLocated = true;
            if (pickedFace >= 0) {
                // Face mode: click just the requested face so its neighbours
                // stay unselected and must absorb the new boundary stations.
                shapeKeys({GLFW_KEY_3});
                Vec2 facePosition{};
                pickedLocated = shapeWs.SceneMeshElementScreenPosition(
                    shapePanel, SceneMeshSelectMode::Face, pickedFace, facePosition);
                if (pickedLocated) {
                    shapeClick(facePosition.x, facePosition.y);
                }
            } else {
                shapeKeys({GLFW_KEY_A});
            }
            shapeKeys({GLFW_KEY_D});
            if (cuts == 2) {
                shapeKeys({GLFW_KEY_2});
            }
            shapeKeys({GLFW_KEY_ENTER});
            const SceneMesh result = shapeWs.SceneObjectMesh(shapePanel, shapeId);
            int quads = 0;
            for (const auto& polygon : result.polygons) {
                quads += polygon.size() == 4 ? 1 : 0;
            }
            check(shapeSaved && pickedLocated && !shapeWs.SceneSubdivideActive() &&
                      shapeWs.SceneMeshEditSelectedCount(shapePanel) > 0 &&
                      static_cast<int>(result.vertices.size()) == expectedVertices &&
                      static_cast<int>(result.polygons.size()) == expectedPolygons &&
                      quads == expectedQuads &&
                      static_cast<int>(SceneMeshBoundaryEdgeCount(result)) == expectedBoundary &&
                      SceneMeshHasValidUVs(result) &&
                      shapeWs.SceneObjectMeshRendererAt(shapePanel, shapeId, 0).faces.size() ==
                          result.polygons.size() &&
                      shapeWs.SceneHistoryLabelAt(
                          shapePanel, shapeWs.SceneHistoryIndex(shapePanel)) ==
                          (cuts == 1 ? "细分" : "细分 2 刀"),
                  description);
            return result;
        };
        SceneMesh triangle;
        triangle.vertices = {{-0.5f, -0.5f, 0.0f}, {0.5f, -0.5f, 0.0f}, {0.0f, 0.5f, 0.0f}};
        triangle.polygons = {{0, 1, 2}};
        SceneMeshResetUVs(triangle);
        runShapeSubdivide(L"subdivide-triangle.iscene", triangle, 2, 10, 9, 0, 9, -1,
                          "a fully selected triangle subdivides into a 3x3 barycentric triangle grid (10 vertices, 9 faces, shared interior edges, 9 outer boundary segments and valid UVs)");
        SceneMesh pentagon;
        for (int i = 0; i < 5; ++i) {
            const float angle = 2.0f * kPi * static_cast<float>(i) / 5.0f;
            pentagon.vertices.push_back(
                {0.5f * std::cos(angle), 0.5f * std::sin(angle), 0.0f});
        }
        pentagon.polygons = {{0, 1, 2, 3, 4}};
        SceneMeshResetUVs(pentagon);
        runShapeSubdivide(L"subdivide-pentagon.iscene", pentagon, 1, 11, 5, 5, 10, -1,
                          "a fully selected pentagon fans out from its centre into five quads with shared radial edges, 10 outer boundary segments and valid UVs");
