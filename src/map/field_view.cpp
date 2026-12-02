#include "map/field_view_internal.h"

namespace swd3e
{

namespace
{

constexpr double kGhostOffsetX = 16.0;   // 0x004AA5E4: the talisman ghost drifts to 16 right of the role
constexpr double kGhostOffsetUp = 64.0;  // 0x004AA5E8 and 64 above it

// The cell of a role moved a step in path direction `direction` (inline in 0x004126A0).
void MoveCell(GameState& state, Role& role, int direction)
{
    if (role.cell == nullptr || direction < 0 || direction >= RolePath::Directions)
    {
        return;
    }

    const std::ptrdiff_t at =
        role.cell - state.map.blocks.data() + FieldView::CellStepX[static_cast<std::size_t>(direction)] +
        static_cast<std::ptrdiff_t>(state.map.width) * FieldView::CellStepY[static_cast<std::size_t>(direction)];
    role.cell = at >= 0 && static_cast<std::size_t>(at) < state.map.blocks.size()
                    ? &state.map.blocks[static_cast<std::size_t>(at)]
                    : nullptr;
}

}  // namespace

FieldView::FieldView(Game& game)
    : game(game)
{
}

// swd3e.exe 0x00435080: the outline of a cell mark: the top and bottom lines as `width / 2` pixel pairs, the sides
// `height` pixels long
void FieldView::FillCellMark(int x, int y, int width, int height, int color)
{
    Game& owner = this->game;
    const int pitch = owner.painter.ScreenPitch();
    const auto pixels = static_cast<std::ptrdiff_t>(pitch) * Display::Height;
    const auto value = static_cast<u16>(color);
    // The lines are written as pixel pairs of (colour << 16) + colour (0x0043019B..0x0043019E): the whole colour is
    // added, so bits above 16 change the second pixel.
    const u32 pairValue = (static_cast<u32>(value) << (CHAR_BIT * sizeof(u16))) + static_cast<u32>(color);
    const auto second = static_cast<u16>(pairValue >> (CHAR_BIT * sizeof(u16)));

    auto put = [&owner, pixels](std::ptrdiff_t at, u16 pixel)
    {
        if (at >= 0 && at < pixels)
        {
            owner.drawSurface[at] = pixel;
        }
    };

    const int pairs = width >> 1;  // sar (0x004301CF)

    for (int pair = 0; pair < pairs; ++pair)
    {
        const std::ptrdiff_t top = x + static_cast<std::ptrdiff_t>(pitch) * y + Painter::PixelsPerPair * pair;
        const std::ptrdiff_t bottom =
            x + static_cast<std::ptrdiff_t>(pitch) * (y + height) + Painter::PixelsPerPair * pair;
        put(top, value);
        put(top + 1, second);
        put(bottom, value);
        put(bottom + 1, second);
    }

    for (int line = 0; line < height; ++line)
    {
        const std::ptrdiff_t left = x + static_cast<std::ptrdiff_t>(pitch) * (y + line);
        put(left, value);
        put(left + Painter::PixelsPerPair * pairs, value);
    }
}

// swd3e.exe 0x00435130: the debug marks of the cells under the screen holding any bit of `mask` (38 x 28 cells from one
// past its corner (offsetX, offsetY) on the map: the camera in the original, the 640x480 screen in the middle of the
// rebuild's wider view), inset by `inset` pixels
void FieldView::MarkCells(u32 mask, int color, int offsetX, int offsetY, int inset)
{
    const int width = this->game.state.map.width;
    const int shiftY = offsetY & MapHeader::TileFraction;
    const int shiftX = -(offsetX & MapHeader::TileFraction);
    int cell = ((offsetX + MapHeader::TileSize) >> MapHeader::TileShift) +
               width * ((offsetY + MapHeader::TileSize) >> MapHeader::TileShift);
    int y = inset - shiftY + MapHeader::TileSize;

    for (int row = 0; row < kScreenRows - kMarkBorder; ++row)
    {
        for (int x = MapHeader::TileSize; x < Display::Width - MapHeader::TileSize - 1; x += MapHeader::TileSize)
        {
            const std::vector<u32>& blocks = this->game.state.map.blocks;
            const u32 value = cell >= 0 && static_cast<std::size_t>(cell) < blocks.size()
                                  ? blocks[static_cast<std::size_t>(cell)]
                                  : 0;

            if ((mask & value) != 0)
            {
                this->FillCellMark(
                    inset + x + shiftX,
                    y,
                    MapHeader::TileFraction - inset,
                    MapHeader::TileFraction - inset,
                    color
                );
            }

            ++cell;
        }

        y += MapHeader::TileSize;
        cell += width - (kScreenColumns - kMarkBorder);
    }
}

// swd3e.exe 0x00414B70: the camera pans by the step of the pan still to go (0x004C30CC across, 0x004C2F98 down); a step
// is cleared once its distance is covered
void FieldView::PanCamera()
{
    Field& field = this->game.field;
    Scene& view = this->game.scene;
    field.StepOriginalPan();

    // The rebuild (deviations.md): with the wider view the story command may hold a pan to 0 inside the map with its
    // step still set (it clears the step by the pan asked for); the wait for the pan (all four 0) would never end.
    if (field.WiderView())
    {
        if (view.panAcross == 0)
        {
            view.panStepX = 0;
        }

        if (view.panDown == 0)
        {
            view.panStepY = 0;
        }
    }

    if (view.panAcross == 0 && view.panDown == 0)
    {
        return;
    }

    // The rebuild (deviations.md): the wider view's edges are not on whole tiles, so the pan the story command held
    // inside the map may be no multiple of its step, or against it, and would never end. Each step goes toward what is
    // left of the pan, at most all of it.
    if (field.WiderView())
    {
        auto toward = [](i32 left, i32 step)
        {
            const i32 most = std::min(std::max(std::abs(step), 1), std::abs(left));
            return left < 0 ? -most : most;
        };

        view.panStepX = toward(view.panAcross, view.panStepX);
        view.panStepY = toward(view.panDown, view.panStepY);
    }

    // The rebuild's continuous motion moves the camera by the step over the frame instead (StartPan).
    if (this->game.smoothMotion)
    {
        this->StartPan(view.panStepX, view.panStepY);
    }
    else
    {
        field.cameraLeft += view.panStepX;
        field.cameraRight += view.panStepX;
        field.cameraTop += view.panStepY;
        field.cameraBottom += view.panStepY;
    }

    const int remaining = view.panDown - view.panStepY;
    view.panAcross -= view.panStepX;
    view.panDown -= view.panStepY;

    if (view.panAcross == 0)
    {
        view.panStepX = 0;
    }

    if (remaining == 0)
    {
        view.panStepY = 0;
    }
}

// swd3e.exe 0x00414EC0: the quake: the camera is offset by the pairs of the shake table (0x004C6624, ended by 0xCFCF)
// in turn, each held for 0x004C6880 frames (on every map: swd3e drops swd32's exception of map 0x16); the camera
// before it is kept to be restored
void FieldView::ShakeCamera()
{
    Field& field = this->game.field;
    Scene& view = this->game.scene;

    this->shakeShift = {0, 0};

    if (view.shake[0] == Scene::ShakeEnd)
    {
        return;
    }

    auto at = static_cast<std::size_t>(view.shakeIndex);

    if (at >= view.shake.size() || view.shake[at] == Scene::ShakeEnd)
    {
        at = 0;
        view.shakeIndex = 0;
    }

    const int dx = view.shake[at];
    const int dy = at + 1 < view.shake.size() ? view.shake[at + 1] : 0;

    if (--view.shakeFrames <= 0)
    {
        view.shakeFrames = view.shakeHold;
        view.shakeIndex = static_cast<i32>(at) + kShakeEntry;
    }

    this->shakeShift = {dx, dy};
    view.quakeCameraLeft = field.cameraLeft;
    field.cameraLeft += dx;
    view.quakeCameraTop = field.cameraTop;
    field.cameraTop += dy;
    field.cameraRight += dx;
    field.cameraBottom += dy;
}

// swd3e.exe 0x00412F60: the frame of the map: the movie, or the overlays, the tiles (8-bit maps through their palette),
// roles, animations, sprites and the screen effects (all but the spotlight left out with story flag 0x48); the fade
// over the map; then the lines, the talk windows, the role heads, the gold, the name boxes of talk command 209, the
// pointer and the notices
void FieldView::Paint()
{
    Game& owner = this->game;
    GameState& state = owner.state;
    Painter& painter = owner.painter;
    Scene& view = owner.scene;
    const Field& field = owner.field;
    // The rebuild's map filling the window (deviations.md): the world over the whole canvas, the interface on the
    // 640x480 screen in it, as is the movie (black around it).
    painter.SetClipClamped(0, 0, field.viewWidth, field.viewHeight);

    if ((view.screenFlags & Scene::SpotlightClip) != 0)
    {
        this->ClipToSpotlight();
    }

    if (this->movie.active != 0)
    {
        // The rebuild's map filling the window (deviations.md): the movie plays on the screen's rows across the
        // canvas, black around the screen.
        if (this->FillsWindow())
        {
            this->BlackenAroundScreen(true);
        }

        this->UpdateMovie();
    }
    else
    {
        this->PaintWorld();
    }

    const bool capture = owner.smoothMotion;
    owner.DrawOnMapScreen();

    // The rebuild's map filling the window (deviations.md): the map's edge inside the canvas cleared before the fade.
    if (owner.mapCanvas != nullptr)
    {
        this->ClearMapEdge(this->Canvas(), owner.mapCanvas->Width());
    }

    // swd3e fades the map alone, before the lines and the interface (swd32 faded the whole frame at its end).
    if (capture)
    {
        const ColorFade& fade = view.fade;
        this->fadeTinted = fade.stepRed != 0.0F || fade.stepGreen != 0.0F || fade.stepBlue != 0.0F;
    }

    this->FadeColors(1);

    if (capture)
    {
        const ColorFade& fade = view.fade;
        this->fadeLevels = {
            static_cast<int>(crt::Ftol(fade.red)),
            static_cast<int>(crt::Ftol(fade.green)),
            static_cast<int>(crt::Ftol(fade.blue)),
        };
    }

    this->DrawLines();
    owner.talk.Draw();
    this->DrawRoleHeads();
    this->DrawGold();
    owner.menuButtonShown = false;
    owner.NameBoxFrame();
    const bool pointer = !state.GameFlag(GameState::NoPointer) && !state.GameFlag(GameState::NoChoicePointer) &&
                         !state.GameFlag(GameState::HideHud);

    // The pointer may lie beside the 640x480 screen when the map fills the window: it is drawn on the whole canvas.
    const bool beside = field.screenX != 0 || field.screenY != 0;

    auto drawPointer = [this, &owner, &field, beside](int x, int y)
    {
        // The rebuild's map filling the window (deviations.md): the pointer left for the end of the frame.
        if (this->pointerLast)
        {
            this->pendingPointer = {x, y};
            this->pointerPending = true;
            return;
        }

        if (!beside)
        {
            owner.DrawPointer(x, y);
            return;
        }

        owner.painter.SetTarget(owner.mapCanvas->Pixels());
        owner.painter.SetClipClamped(0, 0, field.viewWidth, field.viewHeight);
        owner.DrawPointer(x + field.screenX, y + field.screenY);
        owner.DrawOnMapScreen();
    };

    if (pointer && !capture && !beside && !this->pointerLast)
    {
        owner.RefreshCursor();
    }
    else if (pointer && !capture && !beside)
    {
        // RefreshCursor's step, the drawing left for the end of the frame.
        owner.StepPointer();
        drawPointer(state.pointerX, state.pointerY);
    }
    else if (pointer && !capture)
    {
        owner.StepPointer();
        drawPointer(state.pointerX, state.pointerY);
    }

    if (capture)
    {
        // The pointer itself stays out of the interface layer: between frames it is drawn where the mouse is now.
        if (pointer)
        {
            owner.StepPointer();
        }

        this->pointerShown = pointer;

        if (pointer)
        {
            // The rebuild's continuous motion: the picture sways (its act moves its anchor) over the next frame.
            const ActState& act = view.pointerRole.act;
            const std::array<i32, 2> sway = {-act.x, -act.y};
            const u64 key = EffectKey(EffectKind::Pointer, u64{0});
            std::array<i32, 2> shown = this->EffectAt(key, this->pointerSway[0], this->pointerSway[1], true);

            if (std::abs(sway[0] - shown[0]) > kPointerSnap || std::abs(sway[1] - shown[1]) > kPointerSnap)
            {
                shown = sway;
            }

            drawPointer(state.pointerX + shown[0] + act.x, state.pointerY + shown[1] + act.y);
            this->MoveEffect(key, this->pointerSway[0], this->pointerSway[1], sway[0], sway[1], 1, true, kPointerSnap);
            this->pointerSway = sway;
        }
    }

    owner.notices.Draw(owner.smallFont, painter, state, owner.textColors);
}

// The gold at the bottom right of the screen (part of 0x00412F60), unless an event's leader hides it.
void FieldView::DrawGold()
{
    Game& owner = this->game;
    const GameState& state = owner.state;
    const Field& field = owner.field;
    Painter& painter = owner.painter;

    if ((state.leader.id != Role::NoId && state.leader.eventCursor >= kLeaderCursorLimit) ||
        state.GameFlag(GameState::HideHud))
    {
        return;
    }

    // The rebuild's map filling the window keeps the gold at the bottom right of the canvas (deviations.md).
    if (field.screenX != 0 || field.screenY != 0)
    {
        painter.SetClipClamped(0, 0, Display::Width + field.screenX, Display::Height + field.screenY);
    }

    owner.actDrawer.DrawCounter(
        ActDrawer::GoldX + field.screenX,
        ActDrawer::GoldY + field.screenY,
        static_cast<u32>(owner.party.variables[Party::Gold]),
        owner.counterAlpha
    );

    if (field.screenX != 0 || field.screenY != 0)
    {
        painter.SetClipClamped(0, 0, Display::Width, Display::Height);
    }
}

// The rebuild's map filling the window (deviations.md): the pointer Paint left for last, drawn over the frame once
// the map's first columns are cleared (ClearRowStarts): cleared after it, it was cut down the middle of the window
// where the map's left edge lies.
void FieldView::DrawPointerLast()
{
    if (!this->pointerPending)
    {
        return;
    }

    this->pointerPending = false;
    Game& owner = this->game;
    const Field& field = owner.field;
    owner.painter.SetTarget(owner.mapCanvas->Pixels());
    owner.painter.SetClipClamped(0, 0, field.viewWidth, field.viewHeight);
    owner.DrawPointer(this->pendingPointer[0] + field.screenX, this->pendingPointer[1] + field.screenY);
    owner.DrawOnMapScreen();
}

// The rebuild's smooth motion: what the map's last game frame drew after its pointer (the notices, the timer, the
// talisman ghost, the cleared first pixels of the rows and the debug display) drawn again over the map painted between
// game frames, nothing stepped (the timer's digits act kept; the ghost where it is, at the camera of this painting).
void FieldView::DrawFinalAgain()
{
    Game& owner = this->game;
    const Field& field = owner.field;
    owner.notices.Draw(owner.smallFont, owner.painter, owner.state, owner.textColors, false);
    const ActState digits = owner.scene.timerDigits;
    this->DrawTimer(kTimerX, kTimerY, 0);
    owner.scene.timerDigits = digits;
    owner.ghostFollower.DrawShown(owner.archive, owner.painter, field.cameraLeft, field.cameraTop);
    this->ClearRowStarts();

    if (owner.config.debugMode == 1)
    {
        this->DrawDebug(field.ScreenLeft(), field.ScreenTop());
    }
}

// swd3e: the first two pixels of every row of the screen cleared at the end of the map frame (part of 0x00412F60);
// with the camera at the map's left edge they hide the stray pixels of the map's first two columns of tiles. The
// rebuild's map filling the window (deviations.md) clears them at the window's left edge only while the camera is
// there (else the map's columns there are others, the two black ones a line down the window's edge); where the map's
// left edge lies inside the canvas ClearMapEdge clears its first columns before the fade.
void FieldView::ClearRowStarts()
{
    Pixel* screen = this->game.painter.Target();
    const int pitch = this->game.painter.ScreenPitch();
    int rows = Display::Height;

    if (this->FillsWindow())
    {
        const Field& field = this->game.field;

        if (field.cameraLeft >= FieldView::StrayColumns)
        {
            return;
        }

        screen -= this->ScreenAt();
        rows = field.viewHeight;
    }

    for (int row = 0; row < rows; ++row)
    {
        std::fill_n(screen + static_cast<std::ptrdiff_t>(pitch) * row, FieldView::StrayColumns, Pixel{0});
    }
}

// The rebuild's map filling the window (deviations.md): where the map's left edge lies inside the canvas its first
// two columns are cleared as the end of the original's map frame clears the screen's (ClearRowStarts), but right after
// the world: cleared at the end of the frame they were a black line down the middle of the window over the fade (the
// ending's yellow), the talk windows and the pointer.
void FieldView::ClearMapEdge(std::span<Pixel> canvas, int pitch) const
{
    const Field& field = this->game.field;
    const int edge = this->MapEdgeAt(field.cameraLeft);

    if (edge < 0)
    {
        return;
    }

    for (int row = 0; row < field.viewHeight; ++row)
    {
        const std::size_t at =
            static_cast<std::size_t>(row) * static_cast<std::size_t>(pitch) + static_cast<std::size_t>(edge);

        if (at + FieldView::StrayColumns > canvas.size())
        {
            break;
        }

        std::fill_n(canvas.begin() + static_cast<std::ptrdiff_t>(at), FieldView::StrayColumns, Pixel{0});
    }
}

int FieldView::MapEdgeAt(double cameraLeft) const
{
    const Field& field = this->game.field;

    if (!this->FillsWindow() || cameraLeft >= 0.0 || -cameraLeft >= field.viewWidth - FieldView::StrayColumns + 1)
    {
        return -1;
    }

    return static_cast<int>(std::ceil(-cameraLeft));
}

// The rebuild's map filling the window (deviations.md): the clip kept to where the map lies on the canvas, as the
// original's screen never lies past the map: what is drawn past its edge (an effect beside a map narrower than the
// window, 仙界傳送點) is left out, as the original's screen edge cuts it, and the map's cleared first columns
// (ClearRowStarts) lie at the edge instead of down the middle of it.
void FieldView::ClipToMap()
{
    if (!this->FillsWindow())
    {
        return;
    }

    const Field& field = this->game.field;
    const MapHeader& map = this->game.state.map;
    const int left = std::max(0, -field.cameraLeft);
    const int top = std::max(0, -field.cameraTop);
    const int right = std::min(field.viewWidth, MapHeader::TileSize * map.width - field.cameraLeft);
    const int bottom = std::min(field.viewHeight, MapHeader::TileSize * map.height - field.cameraTop);
    this->game.painter.SetClipClamped(left, top, std::max(left, right), std::max(top, bottom));
}

// The spotlight's square of the screen as the clip (part of 0x00412F60).
void FieldView::ClipToSpotlight()
{
    const Scene& view = this->game.scene;
    const int lightX = view.spotlightX + this->originalShift.x;
    const int lightY = view.spotlightY + this->originalShift.y;
    this->game.painter.SetClipClamped(
        lightX - Scene::SpotlightRadius,
        lightY - Scene::SpotlightRadius,
        lightX + Scene::SpotlightRadius,
        lightY + Scene::SpotlightRadius
    );
}

// The map part of the frame without a movie (part of 0x00412F60): the overlays, the tiles, reflections, roles,
// animations, sprites and the screen effects.
void FieldView::PaintWorld()
{
    Game& owner = this->game;
    GameState& state = owner.state;
    Painter& painter = owner.painter;
    Scene& view = owner.scene;
    const Field& field = owner.field;
    bool later = true;
    // The canvas being drawn (a screen of the render scale's blocks between game frames).
    const std::span<Pixel> canvas(
        owner.drawSurface,
        static_cast<std::size_t>(field.viewWidth) * static_cast<std::size_t>(field.viewHeight)
    );

    // The rebuild's view larger than the original's screen shows black where nothing is drawn: past the map's edges,
    // and past an overlay made for the original's screen behind see-through tiles (deviations.md).
    // The rebuild (LayBetween): the white pass of a recording draws what lies on the layers past the first alone.
    // With the overlays laid by the GPU (recordOverlays) the first layer is recorded over white too, without them.
    const bool ground = (this->recordPass != RecordPass::White || this->recordOverlays) && !this->recordSkip;
    constexpr Pixel kRecordWhite = 0xFFFF;
    const Pixel fill = this->recordPass == RecordPass::White ? kRecordWhite : Pixel{0};

    if (ground &&
        (state.GameFlag(GameState::OverlaysFirst) || state.GameFlag(GameState::Spotlight) || field.WiderView()))
    {
        std::fill(canvas.begin(), canvas.end(), fill);
    }

    if ((view.screenFlags & Scene::BlackScreen) != 0)
    {
        if (ground)
        {
            std::fill(canvas.begin(), canvas.end(), fill);
        }
    }
    else
    {
        if (ground && (this->recordPass == RecordPass::None || !this->recordOverlays))
        {
            this->DrawOverlays();
        }

        // The rebuild's map filling the window (deviations.md): the world kept on the map.
        this->ClipToMap();

        if (!state.GameFlag(GameState::PlainScreen) && state.GameFlag(GameState::Spotlight))
        {
            this->ClipToSpotlight();
        }

        const bool scrolled =
            (field.cameraLeft & MapHeader::TileFraction) != 0 || (field.cameraTop & MapHeader::TileFraction) != 0;

        if (ground)
        {
            if (state.map.bitsPerPixel == MapHeader::TrueColorBits)
            {
                scrolled ? this->DrawTiles16Scrolled(0) : this->DrawTiles16(0);
            }
            else
            {
                painter.SetPalette(field.palette.data());
                scrolled ? this->DrawTiles8Scrolled(0) : this->DrawTiles8(0);
            }
        }

        painter.SetPalette(nullptr);

        // swd3e reads story flag 0xB here and does nothing with it (swd32 drew the reflections without it).
        this->DrawRoles();

        // The rebuild (LayBetween): what follows the roles goes to a still layer after the last sprite.
        if (this->recordPass != RecordPass::None)
        {
            this->RecordStill();
        }

        this->DrawItemHints();
        this->DrawAnimations(view.animationsA);
        // The rebuild (LayBetween): the effects moving between game frames are laid apart from the recorded layers.
        const bool moving = this->recordPass == RecordPass::None;

        if (moving)
        {
            this->DrawSprites();
        }

        if (!state.GameFlag(GameState::PlainScreen) && (view.screenFlags & Scene::BlackScreen) == 0)
        {
            if (moving)
            {
                this->DrawLeaves();
                this->DrawLightning();
                this->DrawFireflies();
                this->DrawWeather();
            }

            if (moving)
            {
                this->DrawHeat();
                this->DrawRipples();
            }
        }

        if (!state.GameFlag(GameState::PlainScreen))
        {
            if (moving)
            {
                this->DrawSpotlight();
                this->DrawAnimations(view.animationsB);
            }

            later = false;
        }
    }

    if (later && this->recordPass == RecordPass::None)
    {
        this->ClipToMap();
        this->DrawAnimations(view.animationsB);
    }
}

// The flags a role takes from its cell on entering it (inline in the original): a reflecting cell (bit 11) sets flag
// 29, the shade bits 12..15 go to flags 20..23
void FieldView::UpdateRoleCellFlags(Role& role)
{
    if ((role.flags & Role::CellEffects) == 0)
    {
        return;
    }

    role.flags &= ~(Role::Reflects | Role::CellShades);
    const u32 cell = role.cell != nullptr ? *role.cell : 0;

    if ((cell & MapHeader::Reflecting) != 0)
    {
        role.flags |= Role::Reflects;
    }

    if ((cell & MapHeader::ShadeMask) != 0)
    {
        role.flags |= (cell & MapHeader::ShadeMask) << MapHeader::ShadeShift;
    }
}

// A role on a move whose step lands on a tile (part of 0x004126A0): it leaves its old line; at the end of the move it
// takes the move's act, action and direction, resumes a held move and, for role 1, stops the keys and recentres; its
// cells follow its step.
void FieldView::ArriveMoving(std::size_t index, std::size_t slot, u8 direction)
{
    Game& owner = this->game;
    GameState& state = owner.state;
    Scene& view = owner.scene;
    Field& field = owner.field;
    MoveRecord& move = state.moves[slot];
    Role& role = state.roles[index];
    const u16 id = role.id;
    const i32 leaderId = owner.partyLeaderId;
    field.RemoveRole(
        id,
        static_cast<int>(role.flags & Role::LayerMask),
        (static_cast<u32>(role.y) >> MapHeader::TileShift) - 1,
        0
    );

    if (role.x == move.x && role.y == move.y)
    {
        role.act.speed = 0;
        role.flags = (role.flags & ~(Role::Stepping | Role::FastMove | Role::Arrived)) | Role::Arrived;

        if (move.act != -1)
        {
            role.act.id = move.act;
        }

        if (move.action != -1)
        {
            role.act.action = move.action;
        }

        if (move.direction != -1)
        {
            role.act.direction = move.direction;
        }

        if ((move.mode & MoveRecord::HoldAtEnd) == 0)
        {
            owner.rolePath.ResumeMove(static_cast<int>(index));
            role.act.delay = 0;
            role.flags &= ~Role::Held;
        }

        if (role.id == 1)
        {
            owner.scrollStepY = 0;
            owner.controls.buttons = {};
            owner.scrollStepX = 0;
            owner.walkStepY = 0;
            owner.walkStepX = 0;

            if ((view.screenFlags & Scene::CameraHeld) == 0)
            {
                field.CenterCamera();
            }
        }

        role.flags &= ~Role::PassWalls;
    }

    field.ClearRoleCells(role, leaderId);

    if (direction != MoveRecord::EndOfPath)
    {
        MoveCell(state, role, direction);
    }

    field.MarkRoleCells(role, leaderId);
    move.step = static_cast<u16>((move.step + 1) | MoveRecord::Done);
    this->UpdateRoleCellFlags(role);
}

// A follower whose step lands on a tile (part of 0x004126A0): its cells follow its step.
void FieldView::ArriveFollower(std::size_t index, std::size_t slot, u8 direction)
{
    Game& owner = this->game;
    GameState& state = owner.state;
    Field& field = owner.field;
    MoveRecord& move = owner.scene.followerMoves[slot];
    Role& role = state.roles[index];
    const i32 leaderId = owner.partyLeaderId;
    field.RemoveRole(role.id, static_cast<int>(role.flags & Role::LayerMask), 0, 0);
    field.ClearRoleCells(role, leaderId);
    MoveCell(state, role, direction);
    field.MarkRoleCells(role, leaderId);
    move.step = static_cast<u16>((move.step + 1) | MoveRecord::Done);
    this->UpdateRoleCellFlags(role);
}

// swd3e.exe 0x004126A0: a frame of the map: the screen acts step, the camera and the controlled role move by their
// step, every role on a move steps along it (twice as fast while its act's mask is clear and again with flag 0x4000000;
// at the end it takes the move's act, resumes a held move and, for role 1, stops the keys and recentres), touch roles
// start their event, the followers step, the camera pans and shakes; then the frame is painted with the timer and the
// debug display and shown; the controlled role's cells and trail follow its step, the tile layers cycle, and a shaken
// camera is put back
void FieldView::Render()
{
    Game& owner = this->game;
    GameState& state = owner.state;
    Scene& view = owner.scene;
    Field& field = owner.field;

    // swd3e steps them without a report of a failure.
    for (std::size_t act = view.screenActs.size(); act-- > 0;)
    {
        ActState& slot = view.screenActs[act];

        if (slot.id != 0)
        {
            owner.acts.Run(slot);
        }
    }

    Role& player = state.roles[static_cast<std::size_t>(state.playerRole)];

    // The rebuild's continuous motion moves the controlled role and the camera a millisecond at a time instead.
    if (!owner.smoothMotion)
    {
        const int scroll = owner.state.walkSpeed;
        player.x += scroll * (owner.scrollStepX + owner.walkStepX);
        player.y += scroll * (owner.scrollStepY + owner.walkStepY);
        this->NoteStep(
            static_cast<std::size_t>(state.playerRole),
            scroll * (owner.scrollStepX + owner.walkStepX),
            scroll * (owner.scrollStepY + owner.walkStepY)
        );
        field.cameraLeft += owner.scrollStepX * scroll;
        field.cameraTop += owner.scrollStepY * scroll;
        field.cameraRight += owner.scrollStepX * scroll;
        field.cameraBottom += owner.scrollStepY * scroll;
        field.FollowOriginal({
            scroll * (owner.scrollStepX + owner.walkStepX),
            scroll * (owner.scrollStepY + owner.walkStepY),
        });
    }

    for (MoveRecord& move : state.moves)
    {
        if (move.role == MoveRecord::NoRole || move.step >= MoveRecord::StepMask)
        {
            continue;
        }

        const u16 index = move.role;

        if (index >= GameState::Roles)
        {
            continue;
        }

        Role& role = state.roles[index];

        if ((role.flags & Role::Visible) == 0)
        {
            continue;
        }

        const u16 id = role.id;

        if ((id == state.leader.id && move.Kind() == MoveKind::Path) ||
            ((role.flags & Role::FacesTalker) != 0 && role.talkState == Role::TalkWaiting))
        {
            continue;
        }

        if (role.act.delay == 0)
        {
            int stepX = move.stepX;
            int stepY = move.stepY;

            // role +0xE0, the last field of its act (swd32 read the same field at role +0xD4)
            if (role.act.mask == 0)
            {
                stepX *= kFastFactor;
                stepY *= kFastFactor;
            }

            if ((role.flags & Role::FastMove) != 0)
            {
                stepX *= kFastFactor;
                stepY *= kFastFactor;
            }

            const u8 direction = move.directions[static_cast<std::size_t>(move.step) % move.directions.size()];

            if (direction != MoveRecord::EndOfPath && direction < RolePath::Directions)
            {
                role.act.direction = RolePath::Facing[direction];
            }

            role.x += stepX;
            role.y += stepY;
            this->NoteStep(index, stepX, stepY);

            if (((role.x | role.y) & MapHeader::TileFraction) == 0)
            {
                this->ArriveMoving(index, static_cast<std::size_t>(&move - state.moves.data()), direction);
            }

            if (state.leader.id == Role::NoId && (role.flags & Role::TouchEvent) != 0)
            {
                const std::ptrdiff_t cell = role.cell != nullptr ? role.cell - state.map.blocks.data() : 0;

                if (static_cast<u8>(field.ProbeCells(cell, role.act.width, role.act.height, MapHeader::LeaderCell)) !=
                    0)
                {
                    state.leader.eventOffset = role.eventOffset;
                    state.leader.eventCursor = role.eventCursor;
                    state.leader.event = role.event;
                    state.leader.id = role.id;
                    state.leader.flags = role.flags;
                }
            }
        }

        if (owner.acts.Run(role.act) == 0)
        {
            ErrorBox(
                owner.errors,
                u8"Act Err(picPaint:PathMove)",
                u8"設定錯誤 GUID[%d]\nact[%d] qq[%d] dir[%d]",
                role.id,
                role.act.id,
                role.act.action,
                role.act.direction
            );
        }

        if (index == state.playerRole && (view.screenFlags & Scene::CameraHeld) == 0)
        {
            field.CenterCamera();
        }
    }

    for (u32 follower = 1; follower < static_cast<u32>(view.followerCount) && follower < view.followerMoves.size();
         ++follower)
    {
        MoveRecord& move = view.followerMoves[follower];

        if (move.role == MoveRecord::NoRole || move.role >= GameState::Roles)
        {
            continue;
        }

        Role& role = state.roles[move.role];

        if (move.step >= MoveRecord::StepMask)
        {
            owner.acts.Run(role.act);
            continue;
        }

        if (role.act.delay == 0)
        {
            const u8 direction = move.directions[static_cast<std::size_t>(move.step) % move.directions.size()];

            if (direction < RolePath::Directions)
            {
                role.act.direction = RolePath::Facing[direction];
            }

            role.x += move.stepX;
            role.y += move.stepY;
            this->NoteStep(move.role, move.stepX, move.stepY);

            if (((role.x | role.y) & MapHeader::TileFraction) == 0)
            {
                this->ArriveFollower(move.role, follower, direction);
            }
        }

        if (owner.acts.Run(role.act) == 0)
        {
            ErrorBox(
                owner.errors,
                u8"Act Err(picPaint:CompanyMove)",
                u8"設定錯誤 GUID[%d]\nact[%d] qq[%d] dir[%d]",
                role.id,
                role.act.id,
                role.act.action,
                role.act.direction
            );
        }
    }

    this->PanCamera();
    // The rebuild (deviations.md): where the original's screen lies on the canvas in this frame (before the quake,
    // which the original's screen places do not follow), for what the story places on it.
    this->originalShift = {};

    if (field.WiderView())
    {
        this->originalShift = {field.original.x - field.cameraLeft, field.original.y - field.cameraTop};
    }

    this->ShakeCamera();
    owner.BeginMapCanvas();
    this->CapturePlaces();
    this->movieFrame = this->movie.active != 0;
    // The rebuild's map filling the window (deviations.md): the pointer drawn last (DrawPointerLast).
    this->pointerLast = this->FillsWindow();
    this->Paint();
    this->pointerLast = false;
    this->DrawTimer(kTimerX, kTimerY, 0);
    // swd3e: the talisman ghost drifts towards a point beside the controlled role and is drawn over the frame; then the
    // first two pixels of every row are cleared.
    owner.ghostFollower.Follow(
        static_cast<float>(static_cast<double>(static_cast<u32>(player.x)) + kGhostOffsetX),
        static_cast<float>(static_cast<double>(static_cast<u32>(player.y)) - kGhostOffsetUp)
    );
    owner.ghostFollower.Draw(owner.acts, owner.archive, owner.painter, field.cameraLeft, field.cameraTop);
    this->ClearRowStarts();

    if (owner.config.debugMode == 1)
    {
        this->DrawDebug(field.ScreenLeft(), field.ScreenTop());
    }

    if (owner.smoothMotion)
    {
        this->CaptureLayer(this->finalLayer);
    }

    this->DrawPointerLast();
    owner.EndMapCanvas();
    owner.ShowMapFrame();

    // The rebuild's continuous motion settles the controlled role when it reaches a tile; here only while it stands.
    const bool stepping =
        owner.scrollStepX != 0 || owner.scrollStepY != 0 || owner.walkStepX != 0 || owner.walkStepY != 0;

    if ((player.x & MapHeader::TileFraction) == 0 && (player.y & MapHeader::TileFraction) == 0 &&
        (player.flags & Role::Visible) != 0 && (!owner.smoothMotion || !stepping))
    {
        this->SettlePlayer();
    }

    if ((player.flags & Role::Stepping) == 0 && (player.flags & Role::StepsAct) != 0 && owner.acts.Run(player.act) == 0)
    {
        ErrorBox(
            owner.errors,
            u8"Act Err(PicPaint:Render:MRl)",
            u8"設定錯誤 GUID[%d]\nact[%d] qq[%d] dir[%d]",
            player.id,
            player.act.id,
            player.act.action,
            player.act.direction
        );
    }

    if (++view.layerTick >= view.layerFrames && state.map.layers != 1)
    {
        int layer = view.layerDirection + view.layerIndex;
        view.layerTick = 0;
        view.layerIndex += view.layerDirection;

        if (static_cast<u32>(view.layerIndex) >= static_cast<u32>(state.map.layers))
        {
            view.layerDirection = view.layerDirection != 1 ? 1 : -1;
            layer += kLayerSwing * view.layerDirection;
            view.layerIndex = layer;
        }

        view.layerOffset = layer * view.layerTiles;
    }

    if (view.shake[0] != Scene::ShakeEnd)
    {
        field.cameraLeft = view.quakeCameraLeft;
        field.cameraTop = view.quakeCameraTop;
        // The original's screen is the view; the rebuild's wider view spans its own size (deviations.md).
        field.cameraRight = view.quakeCameraLeft + field.viewWidth;
        field.cameraBottom = view.quakeCameraTop + field.viewHeight;
    }
}

}  // namespace swd3e
