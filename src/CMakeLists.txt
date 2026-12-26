
set ( root_src
  lodepng.cpp
  main.cpp
  md5.cpp
)
set ( basescape_src
  Basescape/BaseInfoState.cpp
  Basescape/BasescapeState.cpp
  Basescape/BaseSwitch.cpp
  Basescape/BaseView.cpp
  Basescape/BuildFacilitiesState.cpp
  Basescape/CraftArmorState.cpp
  Basescape/CraftEquipmentLoadState.cpp
  Basescape/CraftEquipmentSaveState.cpp
  Basescape/CraftEquipmentState.cpp
  Basescape/CraftInfoState.cpp
  Basescape/CraftPilotSelectState.cpp
  Basescape/CraftPilotsState.cpp
  Basescape/CraftSoldiersState.cpp
  Basescape/CraftsState.cpp
  Basescape/CraftWeaponsState.cpp
  Basescape/DismantleFacilityState.cpp
  Basescape/GlobalAlienContainmentState.cpp
  Basescape/GlobalTransfersState.cpp
  Basescape/GlobalManufactureState.cpp
  Basescape/GlobalResearchDiaryState.cpp
  Basescape/GlobalResearchState.cpp
  Basescape/ItemLocationsState.cpp
  Basescape/ItemCountTooltip.cpp
  Basescape/ManageAlienContainmentState.cpp
  Basescape/ManufactureDependenciesTreeState.cpp
  Basescape/ManufactureDeliveryPlanState.cpp
  Basescape/ManufactureDeliveryState.cpp
  Basescape/ManufactureInfoState.cpp
  Basescape/ManufactureStartState.cpp
  Basescape/ManufactureState.cpp
  Basescape/MiniBaseView.cpp
  Basescape/MonthlyCostsState.cpp
  Basescape/NewManufactureListState.cpp
  Basescape/NewResearchListState.cpp
  Basescape/PlaceFacilityState.cpp
  Basescape/PlaceLiftState.cpp
  Basescape/PlaceStartFacilityState.cpp
  Basescape/PurchaseState.cpp
  Basescape/ResearchInfoState.cpp
  Basescape/ResearchState.cpp
  Basescape/SackSoldierState.cpp
  Basescape/SelectStartFacilityState.cpp
  Basescape/SellState.cpp
  Basescape/SoldierArmorState.cpp
  Basescape/SoldierAvatarState.cpp
  Basescape/SoldierBonusState.cpp
  Basescape/SoldierDiaryLightState.cpp
  Basescape/SoldierDiaryMissionState.cpp
  Basescape/SoldierDiaryOverviewState.cpp
  Basescape/SoldierDiaryPerformanceState.cpp
  Basescape/SoldierInfoState.cpp
  Basescape/SoldierMemorialState.cpp
  Basescape/SoldierRankState.cpp
  Basescape/SoldierSortUtil.cpp
  Basescape/SoldiersState.cpp
  Basescape/SoldierTransformationState.cpp
  Basescape/SoldierTransformationListState.cpp
  Basescape/SoldierTransformState.cpp
  Basescape/SoldierVoiceState.cpp
  Basescape/StoresState.cpp
  Basescape/TechTreeSelectState.cpp
  Basescape/TechTreeViewerState.cpp
  Basescape/TradeConfirmState.cpp
  Basescape/TrainingBlocksState.cpp
  Basescape/TransferBaseState.cpp
  Basescape/TransferConfirmState.cpp
  Basescape/TransferItemsState.cpp
  Basescape/TransfersState.cpp
)

set ( battlescape_src
  Battlescape/AbortMissionState.cpp
  Battlescape/ActionMenuItem.cpp
  Battlescape/ActionMenuState.cpp
  Battlescape/AIModule.cpp
  Battlescape/AiCandidates.cpp
  Battlescape/AiCoverMap.cpp
  Battlescape/AiProbe.cpp
  Battlescape/AlienInventory.cpp
  Battlescape/AlienInventoryState.cpp
  Battlescape/AliensCrashState.cpp
  Battlescape/CollapseCore.cpp
  Battlescape/CollapsePilot.cpp
  Battlescape/CollapsePilotData.cpp
  Battlescape/BattlescapeGame.cpp
  Battlescape/BattlescapeGenerator.cpp
  Battlescape/BattlescapeMessage.cpp
  Battlescape/BattlescapeState.cpp
  Battlescape/KillLog.cpp
  Battlescape/BattleState.cpp
  Battlescape/BriefingLightState.cpp
  Battlescape/BriefingState.cpp
  Battlescape/Camera.cpp
  Battlescape/CannotReequipState.cpp
  Battlescape/ReequipManufactureState.cpp
  Battlescape/CommendationLateState.cpp
  Battlescape/CommendationState.cpp
  Battlescape/ConfirmEndMissionState.cpp
  Battlescape/DebriefingState.cpp
  Battlescape/ExperienceOverviewState.cpp
  Battlescape/Explosion.cpp
  Battlescape/ExplosionBState.cpp
  Battlescape/ExtendedBattlescapeLinksState.cpp
  Battlescape/ExtendedInventoryLinksState.cpp
  Battlescape/InfoboxOKState.cpp
  Battlescape/InfoboxState.cpp
  Battlescape/Inventory.cpp
  Battlescape/InventoryLoadState.cpp
  Battlescape/InventoryPersonalState.cpp
  Battlescape/InventorySaveState.cpp
  Battlescape/InventoryState.cpp
  Battlescape/ItemSprite.cpp
  Battlescape/KnowledgeArmor.cpp
  Battlescape/Map.cpp
  Battlescape/MapWeather.cpp
  Battlescape/MapOverlay.cpp
  Battlescape/MapCell.cpp
  Battlescape/MapFx.cpp
  Battlescape/MapLight.cpp
  Battlescape/MapSteps.cpp
  Battlescape/MapAim.cpp
  Battlescape/MapShadows.cpp
  Battlescape/MapEdge.cpp
  Battlescape/MedikitState.cpp
  Battlescape/MedikitView.cpp
  Battlescape/MeleeAttackBState.cpp
  Battlescape/MiniMapState.cpp
  Battlescape/MiniMapView.cpp
  Battlescape/NextTurnState.cpp
  Battlescape/NoExperienceState.cpp
  Battlescape/Particle.cpp
  Battlescape/Pathfinding.cpp
  Battlescape/PathfindingNode.cpp
  Battlescape/PathfindingOpenSet.cpp
  Battlescape/Position.cpp
  Battlescape/PrimeGrenadeState.cpp
  Battlescape/Projectile.cpp
  Battlescape/ProjectileFlyBState.cpp
  Battlescape/PromotionsState.cpp
  Battlescape/PsiAttackBState.cpp
  Battlescape/ScannerState.cpp
  Battlescape/ScannerView.cpp
  Battlescape/SkillMenuState.cpp
  Battlescape/SoldierStatChangeState.cpp
  Battlescape/TileEngine.cpp
  Battlescape/TurnDiaryState.cpp
  Battlescape/UnitDieBState.cpp
  Battlescape/UnitFallBState.cpp
  Battlescape/UnitInfoState.cpp
  Battlescape/UnitPanicBState.cpp
  Battlescape/UnitSprite.cpp
  Battlescape/UnitTeleportingState.cpp
  Battlescape/UnitTurnBState.cpp
  Battlescape/UnitWalkBState.cpp
  Battlescape/WarningMessage.cpp
)

set ( engine_src
  Engine/Action.cpp
  Engine/Adlib/adlplayer.cpp
  Engine/Adlib/fmopl.cpp
  Engine/AdlibMusic.cpp
  Engine/CatFile.cpp
  Engine/CrashTrace.cpp
  Engine/CrossPlatform.cpp
  Engine/FastLineClip.cpp
  Engine/Feedback.cpp
  Engine/FileMap.cpp
  Engine/FlcPlayer.cpp
  Engine/Font.cpp
  Engine/Game.cpp
  Engine/GMCat.cpp
  Engine/HdBase.cpp
  Engine/HdBaseLife.cpp
  Engine/HdBaseScene.cpp
  Engine/HdCraftBack.cpp
  Engine/HdCraftLights.cpp
  Engine/HdCraftRoute.cpp
  Engine/HdFx.cpp
  Engine/HdShots.cpp
  Engine/HdItems.cpp
  Engine/HdOutline.cpp
  Engine/HdRadar.cpp
  Engine/HdPilotVoice.cpp
  Engine/HdBattleHud.cpp
  Engine/HdKillCam.cpp
  Engine/HdVideo.cpp
  Engine/HdBlit.cpp
  Engine/HdCanvas.cpp
  Engine/HdSmooth.cpp
  Engine/HdSmoke.cpp
  Engine/HdFire.cpp
  Engine/HdWeather.cpp
  Engine/HdWeatherExtras.cpp
  Engine/HdUi.cpp
  Engine/HdSprites.cpp
  Engine/HdPaletteShift.cpp
  Engine/HdUiArt.cpp
  Engine/HdFont.cpp
  Engine/HdUiDraw.cpp
  Engine/HdScreens.cpp
  Engine/HdTest.cpp
  Engine/HdControl.cpp
  Engine/HdWorkers.cpp
  Engine/HdGpu.cpp
  Engine/HdGpuCanvas.cpp
  Engine/HdGpuWorld.cpp
  Engine/HdTurn.cpp
  Engine/HdTurnGroups.cpp
  Engine/HdUpdateNotice.cpp
  Engine/HdChatNotice.cpp
  Engine/HdPlateCanvas.cpp
  Engine/HdTrackNotice.cpp
  Interface/MusicNoteButton.cpp
  Engine/HdScreenThemes.cpp
  Engine/HdPresets.cpp
  Engine/InteractiveSurface.cpp
  Engine/Language.cpp
  Engine/LanguagePlurality.cpp
  Engine/LocalizedText.cpp
  Engine/LuaSandbox.cpp
  Engine/ModCheck.cpp
  Engine/ModInfo.cpp
  Engine/Music.cpp
  Engine/OpenGL.cpp
  Engine/OptionInfo.cpp
  Engine/Options.cpp
  Engine/Palette.cpp
  Engine/RNG.cpp
  Engine/Scalers/hq2x.cpp
  Engine/Scalers/hq3x.cpp
  Engine/Scalers/hq4x.cpp
  Engine/Scalers/init.cpp
  Engine/Scalers/scale2x.cpp
  Engine/Scalers/scale3x.cpp
  Engine/Scalers/scalebit.cpp
  Engine/Scalers/xbrz.cpp
  Engine/Screen.cpp
  Engine/Script.cpp
  Engine/Sound.cpp
  Engine/SoundSet.cpp
  Engine/State.cpp
  Engine/Surface.cpp
  Engine/SurfaceSet.cpp
  Engine/Timer.cpp
  Engine/TouchState.cpp
  Engine/Unicode.cpp
  Engine/Yaml.cpp
  Engine/Zoom.cpp
)

set ( geoscape_src
  Geoscape/AlienBaseState.cpp
  Geoscape/AllocatePsiTrainingState.cpp
  Geoscape/AllocateTrainingState.cpp
  Geoscape/BaseDefenseState.cpp
  Geoscape/BaseDestroyedState.cpp
  Geoscape/BaseNameState.cpp
  Geoscape/BuildNewBaseState.cpp
  Geoscape/ConfirmCydoniaState.cpp
  Geoscape/ConfirmDestinationState.cpp
  Geoscape/CraftLaunchState.cpp
  Geoscape/ConfirmLandingState.cpp
  Geoscape/ConfirmNewBaseState.cpp
  Geoscape/CraftErrorState.cpp
  Geoscape/CraftNotEnoughPilotsState.cpp
  Geoscape/CraftPatrolState.cpp
  Geoscape/DogfightErrorState.cpp
  Geoscape/DogfightExperienceState.cpp
  Geoscape/DogfightState.cpp
  Geoscape/ExtendedGeoscapeLinksState.cpp
  Geoscape/FundingState.cpp
  Geoscape/GeoscapeCraftState.cpp
  Geoscape/GeoscapeEventState.cpp
  Geoscape/GeoscapeGlobalTransfers.cpp
  Geoscape/GeoscapeState.cpp
  Geoscape/Globe.cpp
  Geoscape/GraphsState.cpp
  Geoscape/InterceptState.cpp
  Geoscape/ItemsArrivingState.cpp
  Geoscape/LowFuelState.cpp
  Geoscape/MissionDetectedState.cpp
  Geoscape/MonthlyReportState.cpp
  Geoscape/MultipleTargetsState.cpp
  Geoscape/NewPossibleCraftState.cpp
  Geoscape/NewPossibleFacilityState.cpp
  Geoscape/NewPossibleManufactureState.cpp
  Geoscape/NewPossiblePurchaseState.cpp
  Geoscape/NewPossibleResearchState.cpp
  Geoscape/ProductionCompleteState.cpp
  Geoscape/PsiTrainingState.cpp
  Geoscape/ResearchCompleteState.cpp
  Geoscape/ResearchRequiredState.cpp
  Geoscape/SelectDestinationState.cpp
  Geoscape/SelectMusicTrackState.cpp
  Geoscape/TargetInfoState.cpp
  Geoscape/TrainingFinishedState.cpp
  Geoscape/TrainingState.cpp
  Geoscape/UfoDetectedState.cpp
  Geoscape/UfoLostState.cpp
  Geoscape/UfoTrackerState.cpp
)

set ( interface_src
  Interface/ArrowButton.cpp
  Interface/Bar.cpp
  Interface/BattlescapeButton.cpp
  Interface/ComboBox.cpp
  Interface/Cursor.cpp
  Interface/FpsCounter.cpp
  Interface/Frame.cpp
  Interface/ImageButton.cpp
  Interface/NumberText.cpp
  Interface/ProgressBar.cpp
  Interface/ScrollBar.cpp
  Interface/Slider.cpp
  Interface/Text.cpp
  Interface/TextButton.cpp
  Interface/TextEdit.cpp
  Interface/TextList.cpp
  Interface/ToggleTextButton.cpp
  Interface/Window.cpp
)

set ( menu_src
  Menu/AbandonGameState.cpp
  Menu/AdultChoiceState.cpp
  Menu/ConfirmLoadState.cpp
  Menu/CutsceneState.cpp
  Menu/DeleteGameState.cpp
  Menu/ErrorMessageState.cpp
  Menu/GentleChoiceState.cpp
  Menu/ListGamesState.cpp
  Menu/ListLoadOriginalState.cpp
  Menu/ListLoadState.cpp
  Menu/ListSaveState.cpp
  Menu/LanguageChoiceState.cpp
  Menu/LoadGameState.cpp
  Menu/MainMenuState.cpp
  Menu/NewBattleState.cpp
  Menu/NewGameState.cpp
  Menu/NotesState.cpp
  Menu/OptionsAdvancedState.cpp
  Menu/OptionsAudioState.cpp
  Menu/OptionsBaseState.cpp
  Menu/OptionsBattlescapeState.cpp
  Menu/OptionsConfirmState.cpp
  Menu/OptionsControlsState.cpp
  Menu/OptionsDefaultsState.cpp
  Menu/OptionsFoldersState.cpp
  Menu/OptionDetailState.cpp
  Menu/OptionsCustomColorState.cpp
  Menu/OptionsButtonFaceState.cpp
  Menu/OptionsButtonInkState.cpp
  Menu/OptionsScreenThemesState.cpp
  Menu/HdLabPasswordState.cpp
  Menu/HdPresetState.cpp
  Menu/OptionsHdState.cpp
  Menu/OptionsGeoscapeState.cpp
  Menu/ModConfirmExtendedState.cpp
  Menu/ModListState.cpp
  Menu/ReportsState.cpp
  Menu/OptionsNoAudioState.cpp
  Menu/OptionsVideoState.cpp
  Menu/LuaScreenState.cpp
  Menu/PauseState.cpp
  Menu/SaveGameState.cpp
  Menu/SetWindowedRootState.cpp
  Menu/SlideshowState.cpp
  Menu/StartState.cpp
  Menu/StatisticsState.cpp
  Menu/TestPaletteState.cpp
  Menu/TestState.cpp
  Menu/VideoState.cpp
)

set ( mod_src
  Mod/AlienDeployment.cpp
  Mod/AlienRace.cpp
  Mod/Armor.cpp
  Mod/ArticleDefinition.cpp
  Mod/City.cpp
  Mod/CustomPalettes.cpp
  Mod/ExtraSounds.cpp
  Mod/ExtraSprites.cpp
  Mod/ExtraStrings.cpp
  Mod/LuaHost.cpp
  Mod/MapBlock.cpp
  Mod/MapData.cpp
  Mod/MapDataSet.cpp
  Mod/MapScript.cpp
  Mod/MCDPatch.cpp
  Mod/Mod.cpp
  Mod/Polygon.cpp
  Mod/Polyline.cpp
  Mod/RuleAlienMission.cpp
  Mod/RuleArcScript.cpp
  Mod/RuleBaseFacility.cpp
  Mod/RuleCommendations.cpp
  Mod/RuleConverter.cpp
  Mod/RuleCountry.cpp
  Mod/RuleCraft.cpp
  Mod/RuleCraftWeapon.cpp
  Mod/RuleDamageType.cpp
  Mod/RuleEnviroEffects.cpp
  Mod/RuleEvent.cpp
  Mod/RuleEventScript.cpp
  Mod/RuleGlobe.cpp
  Mod/RuleInterface.cpp
  Mod/RuleInventory.cpp
  Mod/RuleItem.cpp
  Mod/RuleItemCategory.cpp
  Mod/RuleManufacture.cpp
  Mod/RuleManufactureShortcut.cpp
  Mod/RuleMissionScript.cpp
  Mod/RuleMusic.cpp
  Mod/RuleRegion.cpp
  Mod/RuleResearch.cpp
  Mod/RuleSkill.cpp
  Mod/RuleSoldier.cpp
  Mod/RuleSoldierBonus.cpp
  Mod/RuleSoldierTransformation.cpp
  Mod/RuleStartingCondition.cpp
  Mod/RuleStatBonus.cpp
  Mod/RuleTerrain.cpp
  Mod/RuleUfo.cpp
  Mod/RuleVideo.cpp
  Mod/RuleVoiceSet.cpp
  Mod/RuleWeaponSet.cpp
  Mod/SoldierNamePool.cpp
  Mod/SoundDefinition.cpp
  Mod/StatString.cpp
  Mod/StatStringCondition.cpp
  Mod/Texture.cpp
  Mod/UfoTrajectory.cpp
  Mod/Unit.cpp
)

set ( savegame_src
  Savegame/AlienBase.cpp
  Savegame/AlienMission.cpp
  Savegame/AlienStrategy.cpp
  Savegame/Base.cpp
  Savegame/BaseFacility.cpp
  Savegame/BattleItem.cpp
  Savegame/BattleUnit.cpp
  Savegame/Country.cpp
  Savegame/Craft.cpp
  Savegame/CraftWeapon.cpp
  Savegame/CraftWeaponProjectile.cpp
  Savegame/EquipmentLayoutItem.cpp
  Savegame/GameTime.cpp
  Savegame/GeoscapeEvent.cpp
  Savegame/HitLog.cpp
  Savegame/ItemContainer.cpp
  Savegame/MissionSite.cpp
  Savegame/MovingTarget.cpp
  Savegame/Node.cpp
  Savegame/Production.cpp
  Savegame/RankCount.cpp
  Savegame/Region.cpp
  Savegame/ResearchProject.cpp
  Savegame/SaveConverter.cpp
  Savegame/SavedBattleGame.cpp
  Savegame/SavedGame.cpp
  Savegame/SerializationHelper.cpp
  Savegame/Soldier.cpp
  Savegame/SoldierAvatar.cpp
  Savegame/SoldierDeath.cpp
  Savegame/SoldierDiary.cpp
  Savegame/Target.cpp
  Savegame/Tile.cpp
  Savegame/Transfer.cpp
  Savegame/Ufo.cpp
  Savegame/Vehicle.cpp
  Savegame/Waypoint.cpp
  Savegame/WeightedOptions.cpp
)

set ( ufopedia_src
  Ufopaedia/ArticleState.cpp
  Ufopaedia/ArticleStateArmor.cpp
  Ufopaedia/ArticleStateBaseFacility.cpp
  Ufopaedia/ArticleStateCraft.cpp
  Ufopaedia/ArticleStateCraftWeapon.cpp
  Ufopaedia/ArticleStateItem.cpp
  Ufopaedia/ArticleStateSoldier.cpp
  Ufopaedia/ArticleStateText.cpp
  Ufopaedia/ArticleStateTextImage.cpp
  Ufopaedia/ArticleStateTFTD.cpp
  Ufopaedia/ArticleStateTFTDArmor.cpp
  Ufopaedia/ArticleStateTFTDCraft.cpp
  Ufopaedia/ArticleStateTFTDCraftWeapon.cpp
  Ufopaedia/ArticleStateTFTDFacility.cpp
  Ufopaedia/ArticleStateTFTDItem.cpp
  Ufopaedia/ArticleStateTFTDUso.cpp
  Ufopaedia/ArticleStateTFTDVehicle.cpp
  Ufopaedia/ArticleStateUfo.cpp
  Ufopaedia/ArticleStateUnit.cpp
  Ufopaedia/ArticleStateVehicle.cpp
  Ufopaedia/StatsForNerdsState.cpp
  Ufopaedia/Ufopaedia.cpp
  Ufopaedia/UfopaediaSelectState.cpp
  Ufopaedia/UfopaediaStartState.cpp
)

set ( rapidyaml_src
  ../libs/rapidyaml/c4/base64.cpp
  ../libs/rapidyaml/c4/char_traits.cpp
  ../libs/rapidyaml/c4/error.cpp
  ../libs/rapidyaml/c4/format.cpp
  ../libs/rapidyaml/c4/language.cpp
  ../libs/rapidyaml/c4/memory_resource.cpp
  ../libs/rapidyaml/c4/memory_util.cpp
  ../libs/rapidyaml/c4/utf.cpp
  ../libs/rapidyaml/c4/yml/common.cpp
  ../libs/rapidyaml/c4/yml/node.cpp
  ../libs/rapidyaml/c4/yml/node_type.cpp
  ../libs/rapidyaml/c4/yml/parse.cpp
  ../libs/rapidyaml/c4/yml/preprocess.cpp
  ../libs/rapidyaml/c4/yml/reference_resolver.cpp
  ../libs/rapidyaml/c4/yml/tag.cpp
  ../libs/rapidyaml/c4/yml/tree.cpp
  ../libs/rapidyaml/c4/yml/version.cpp

)

set ( cxx_src
    ${root_src}
    ${basescape_src}
    ${battlescape_src}
    ${engine_src}
    ${geoscape_src}
    ${interface_src}
    ${menu_src}
    ${mod_src}
    ${savegame_src}
    ${ufopedia_src}
    ${rapidyaml_src}
)

set ( c_src
  ../libs/miniz/miniz.c
  ../libs/lua/oxce_lua.cpp
)
set_property ( SOURCE ${c_src} APPEND PROPERTY COMPILE_DEFINITIONS MINIZ_NO_STDIO )

# the packed collapse pilot table (tools/collapse_blob.py) built into the exe; the stand build takes the experimental
# buildings too
if ( OXCE_AI_DEV )
  set ( collapse_blob_in "${CMAKE_CURRENT_SOURCE_DIR}/Battlescape/CollapsePilotData.bin" )
else ()
  set ( collapse_blob_in "${CMAKE_CURRENT_SOURCE_DIR}/Battlescape/CollapsePilotData.player.bin" )
endif ()
set ( collapse_blob_c "${CMAKE_CURRENT_BINARY_DIR}/CollapsePilotBlob.c" )
add_custom_command ( OUTPUT "${collapse_blob_c}"
  COMMAND ${CMAKE_COMMAND} -DIN=${collapse_blob_in} -DOUT=${collapse_blob_c} -DNAME=collapse_blob -P "${CMAKE_SOURCE_DIR}/cmake/bin2c.cmake"
  DEPENDS "${collapse_blob_in}" "${CMAKE_SOURCE_DIR}/cmake/bin2c.cmake" VERBATIM )
set ( c_src ${c_src} "${collapse_blob_c}" )
set_property ( SOURCE Engine/Scalers/xbrz.cpp APPEND_STRING PROPERTY COMPILE_FLAGS -Wno-unused\ )

set ( data_install_dir bin )
if ( "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" AND "${CMAKE_BUILD_TYPE}" STREQUAL "Debug" )
  set_property ( SOURCE Engine/Options.cpp APPEND PROPERTY COMPILE_DEFINITIONS _DEBUG )
  set_property ( SOURCE OpenXcom.rc APPEND PROPERTY COMPILE_DEFINITIONS _DEBUG )
endif ()
if ( "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" )
  # attempt to limit the executable size
  set_property ( SOURCE ${cxx_src} APPEND_STRING PROPERTY COMPILE_FLAGS -femit-struct-debug-reduced\ )
endif ()
if ( "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang" )
  # C++ - only warnings
  # C and C++ warnings
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wall\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wextra\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Winit-self\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wmissing-include-dirs\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wunknown-pragmas\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wmissing-format-attribute\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wredundant-decls\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wformat-security\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wtype-limits\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wempty-body\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wuninitialized\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wignored-qualifiers\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wno-unused-parameter\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wno-inline\ )
  # the answer of a [[nodiscard]] function left unlooked at (HdWorkers::run: a batch that is not whole would be
  # kept) stops the build. Windows only: elsewhere the C library marks its own functions the same way
  if ( WIN32 )
    set_property ( SOURCE ${cxx_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Werror=unused-result\ )
  endif ()
  if ( "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" )
    # apple clang 11.0 goes crazy with -Wshadow on the yaml-cpp source code
    set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wshadow\ )
    # add warning flags recognized by g++ but not by clang
    set_property ( SOURCE ${cxx_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wsuggest-override\ )
    set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wclobbered\ )
    set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Wlogical-op\ )
  elseif ( CMAKE_CXX_COMPILER_ID MATCHES "Clang" )
    # add warning flags recognized by clang but not by g++
  endif ()
  if ( FATAL_WARNING )
    set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Werror\ )
  endif ()
endif ()

if ( CMAKE_CXX_COMPILER_ID MATCHES "Clang" )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -Qunused-arguments\ )
  set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS -pipe\ )
  if ( ENABLE_CLANG_ANALYSIS )
    set_property ( SOURCE ${cxx_src} ${c_src} APPEND_STRING PROPERTY COMPILE_FLAGS --analyze\ )
  endif ()
endif ()

if ( MSVC )
  # Set warning levels for Debug and Release with debug info
  set ( CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /W${MSVC_WARNING_LEVEL}" )
  set ( CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO} /W${MSVC_WARNING_LEVEL}" )
  if ( FATAL_WARNING )
    add_compile_options ( /WX )
  endif ( FATAL_WARNING )
  set ( CMAKE_EXE_LINKER_FLAGS "/manifest:no" )
  set ( CMAKE_MODULE_LINKER_FLAGS "/manifest:no" )
  set ( CMAKE_SHARED_LINKER_FLAGS="/manifest:no" )
endif ()

if ( DUMP_CORE )
  set_property ( SOURCE main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DUMP_CORE )
endif ()

if ( EMBED_ASSETS )
  set_property ( SOURCE OpenXcom.rc APPEND PROPERTY COMPILE_DEFINITIONS EMBED_ASSETS )
  set_property ( SOURCE Engine/CrossPlatform.cpp APPEND PROPERTY COMPILE_DEFINITIONS EMBED_ASSETS )
  set_property ( SOURCE Engine/Options.cpp APPEND PROPERTY COMPILE_DEFINITIONS EMBED_ASSETS )
  add_custom_command ( OUTPUT "${CMAKE_BINARY_DIR}/common.zip" COMMAND zip -r -FS "${CMAKE_BINARY_DIR}/common.zip" .
                        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/common" )
  add_custom_command ( OUTPUT "${CMAKE_BINARY_DIR}/standard.zip" COMMAND zip -r -FS "${CMAKE_BINARY_DIR}/standard.zip" .
                        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/standard" )
  add_custom_target ( zips DEPENDS "${CMAKE_BINARY_DIR}/common.zip" "${CMAKE_BINARY_DIR}/standard.zip" )
endif ()

if ( WIN32 )
  set ( application_type WIN32 )
  set ( openxcom_icon OpenXcom.rc )
  # Ninja does not scan .rc includes: rebuild the version resource when version.h changes
  set_source_files_properties ( OpenXcom.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/version.h;${CMAKE_CURRENT_SOURCE_DIR}/resource.h" )
endif ()

if ( UNIX AND EMBED_ASSETS )
  enable_language(ASM)
  set ( embed_src OpenXcom.s )
  set_property ( SOURCE OpenXcom.s PROPERTY COMPILE_FLAGS -I${CMAKE_BINARY_DIR} )
endif ()

set ( openxcom_src ${c_src} ${cxx_src} ${embed_src} )
set ( install_dest RUNTIME )
set ( set_exec_path ON )
set ( install_dest_dir bin )
if ( NOT "${DATADIR}" STREQUAL "" )
  add_definitions( -DDATADIR="${DATADIR}" )
endif ()
if ( UNIX AND NOT APPLE )
  set ( data_install_dir "${CMAKE_INSTALL_FULL_DATADIR}/openxcom" )
  set_property ( SOURCE main.cpp APPEND PROPERTY COMPILE_DEFINITIONS INSTALLDIR="${data_install_dir}/" )
endif ()
if ( APPLE )
  set ( sdl_src "${MACOS_SDLMAIN_M_PATH}" )
  set ( openxcom_src ${openxcom_src} ${sdl_src} )
  set ( openxcom_icon "${PROJECT_SOURCE_DIR}/res/mac/AppIcon.icns" )
  if ( CREATE_BUNDLE )
    set ( application_type MACOSX_BUNDLE )
    set_source_files_properties( ${openxcom_icon} PROPERTIES MACOSX_PACKAGE_LOCATION Resources )
    set ( MACOSX_BUNDLE_ICON_FILE "AppIcon.icns" )
    set ( MACOSX_BUNDLE_INFO_STRING ${CPACK_PACKAGE_VENDOR} )
    set ( MACOSX_BUNDLE_GUI_IDENTIFIER "SupSuper.openxcom" )
    set ( MACOSX_BUNDLE_LONG_VERSION_STRING ${CPACK_PACKAGE_VERSION} )
    set ( MACOSX_BUNDLE_SHORT_VERSION_STRING "${CPACK_PACKAGE_VERSION_MAJOR}.${CPACK_PACKAGE_VERSION_MINOR}" )
    set ( MACOSX_BUNDLE_COPYRIGHT "Copyright © 2018 OpenXcom Developers. All rights reserved." )
    set ( EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR} )
    set ( install_dest BUNDLE )
    set ( set_exec_path OFF )
    set ( install_dest_dir "" )
    set ( data_install_dir bin )
    if ( "${CMAKE_GENERATOR}" STREQUAL "Xcode" )
      set ( bundle_path "${EXECUTABLE_OUTPUT_PATH}/${CMAKE_BUILD_TYPE}/openxcom.app" )
    else ()
      set ( bundle_path "${EXECUTABLE_OUTPUT_PATH}/openxcom.app" )
    endif ()
  else ()
    set ( data_install_dir "${CMAKE_INSTALL_FULL_DATADIR}/openxcom" )
    add_definitions( -DINSTALLDIR="${data_install_dir}/" )
  endif ()
endif ()
if ( set_exec_path )
  set ( EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR}/bin )
endif ()

if ( FORCE_INSTALL_DATA_TO_BIN )
  set ( data_install_dir bin )
endif ()

if (( APPLE AND CREATE_BUNDLE ) OR CPACK_GENERATOR STREQUAL "7Z" )
  set ( CMAKE_INSTALL_BINDIR "." )
endif ()

add_executable ( openxcom  ${application_type} ${openxcom_src} ${openxcom_icon} )

# tests/parsers: the tests of the data parsers linked with the game's own code - a build of its own, never the player's
if ( OXCE_PARSERS_TEST )
  include ( "${OXCE_PARSERS_TEST}/hook.cmake" )
endif ()

if ( EMBED_ASSETS )
  add_dependencies(openxcom zips)
endif ()

install ( TARGETS openxcom ${install_dest} DESTINATION ${CMAKE_INSTALL_BINDIR} )
# Extra link flags for Windows. They need to be set before the SDL/YAML link flags, otherwise you will get strange link errors ('Undefined reference to WinMain@16')
if ( WIN32 )
  set ( basic_windows_libs advapi32.lib shell32.lib shlwapi.lib wininet.lib urlmon.lib )
  if ( MINGW )
    set ( basic_windows_libs ${basic_windows_libs} mingw32 -mwindows )
    set ( static_flags  -static )
    set ( SDLMIXER_LIBRARY "${SDLMIXER_LIBRARY} -lwinmm" )
  endif ()
  set ( system_libs ${basic_windows_libs} SDLmain ${static_flags} )
endif ()

# backtrace(3) requires libexecinfo on some *BSD systems
if (${CMAKE_SYSTEM_NAME} MATCHES FreeBSD OR ${CMAKE_SYSTEM_NAME} MATCHES NetBSD OR ${CMAKE_SYSTEM_NAME} MATCHES OpenBSD)
  set ( system_libs -lexecinfo )
endif ()

if (WIN32)
  # crashDump names functions by the export table (dbghelp reads only it, checked 27.10): the COFF symbol table
  # (12 MB of the exe) is not read by anything. A Debug build keeps its symbols for the debugger instead: without
  # inlining it has more functions than an export table holds (ld: "export ordinal too large", 65535 at most)
  if ( NOT "${CMAKE_BUILD_TYPE}" STREQUAL "Debug" )
    set(CMAKE_EXE_LINKER_FLAGS "-Wl,--export-all-symbols -s")
  endif ()
  set(WIN32_LIBS imagehlp dbghelp)
endif(WIN32)

if ( OXCE_BUNDLED_SDL_IMAGE )
  # SDL_image 1.2 of the fixed SDL-1.2 branch, all the formats the package of MSYS2 had (libs/SDL_image/README_OXCE.md)
  set ( sdl_image_dir ${CMAKE_SOURCE_DIR}/libs/SDL_image )
  add_library ( oxce_sdl_image STATIC
    ${sdl_image_dir}/IMG.c ${sdl_image_dir}/IMG_bmp.c ${sdl_image_dir}/IMG_gif.c ${sdl_image_dir}/IMG_jpg.c
    ${sdl_image_dir}/IMG_lbm.c ${sdl_image_dir}/IMG_pcx.c ${sdl_image_dir}/IMG_png.c ${sdl_image_dir}/IMG_pnm.c
    ${sdl_image_dir}/IMG_tga.c ${sdl_image_dir}/IMG_tif.c ${sdl_image_dir}/IMG_webp.c ${sdl_image_dir}/IMG_xcf.c
    ${sdl_image_dir}/IMG_xpm.c ${sdl_image_dir}/IMG_xv.c )
  target_compile_definitions ( oxce_sdl_image PRIVATE LOAD_BMP LOAD_GIF LOAD_JPG LOAD_LBM LOAD_PCX LOAD_PNG LOAD_PNM
    LOAD_TGA LOAD_TIF LOAD_WEBP LOAD_XCF LOAD_XPM LOAD_XV )
  # (the code of others: its warnings are not ours to fix; the flags of the game's build type apply as to any file)
  target_compile_options ( oxce_sdl_image PRIVATE -w )
  set ( system_libs ${system_libs} oxce_sdl_image )
endif ()

if ( WIN32 )
  # static MSYS2/MinGW link set for the portable Windows build
  target_link_libraries ( openxcom ${system_libs} ${PKG_DEPS_LDFLAGS} ${EXTRA_XCOM_LIBS} ${WIN32_LIBS} -Wl,--start-group jpeg png z tiff webp mad vorbisfile vorbis -l:libogg.a mikmod -l:libwinpthread.a winmm dxguid dinput8 ole32 oleaut32 imm32 version setupapi jbig zstd lzma lerc deflate sharpyuv -l:libFLAC.dll.a -Wl,--end-group )
else ()
  # the HD renderer draws on std::thread workers
  find_package ( Threads REQUIRED )
  target_link_libraries ( openxcom ${system_libs} ${PKG_DEPS_LDFLAGS} ${EXTRA_XCOM_LIBS} ${WIN32_LIBS} Threads::Threads )
endif ()

# Pack libraries into bundle and link executable appropriately
if ( APPLE AND CREATE_BUNDLE )
  include ( PostprocessBundle )
  postprocess_bundle ( openxcom ${bundle_path} )
endif ()

if ( NOT EMBED_ASSETS )
  set ( bin_data_dirs TFTD UFO common standard )
  foreach ( binpath ${bin_data_dirs} )
    if ( APPLE AND CREATE_BUNDLE )
      add_custom_command ( TARGET openxcom
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/bin/${binpath} ${bundle_path}/Contents/Resources/${binpath}
	    VERBATIM )
    else ()
      add_custom_command ( TARGET openxcom
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/bin/${binpath} ${EXECUTABLE_OUTPUT_PATH}/${binpath}
	    VERBATIM )
      install ( DIRECTORY ${CMAKE_SOURCE_DIR}/bin/${binpath} DESTINATION ${data_install_dir} )
    endif ()
  endforeach ()
endif ()

# Copy Windows DLLs to bin folder
if ( FALSE )
  if ( CMAKE_CL_64 )
    file ( GLOB Windows_dll "${DEPS_DIR}/lib/x64/*.dll" )
  else ( )
    file ( GLOB Windows_dll "${DEPS_DIR}/lib/Win32/*.dll" )
  endif()
  foreach ( dll ${Windows_dll} )
    add_custom_command ( TARGET openxcom
      POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy ${dll} ${EXECUTABLE_OUTPUT_PATH}
	  VERBATIM )
    install ( FILES ${dll} DESTINATION bin)
  endforeach()
endif ()

#Setup source groups for IDE
if ( MSVC OR "${CMAKE_GENERATOR}" STREQUAL "Xcode" )
  source_group ( "Basescape" FILES ${basescape_src} )
  source_group ( "Battlescape" FILES ${battlescape_src} )
  source_group ( "Engine" FILES ${engine_src} )
  source_group ( "Geoscape" FILES ${geoscape_src} )
  source_group ( "Interface" FILES ${interface_src} )
  source_group ( "Menu" FILES ${menu_src} )
  source_group ( "Mod" FILES ${mod_src} )
  source_group ( "Savegame" FILES ${savegame_src} )
  source_group ( "Ufopedia" FILES ${ufopedia_src} )
  if ( APPLE )
    source_group ( "SDL" FILES ${sdl_src} )
  endif ()
endif ()
