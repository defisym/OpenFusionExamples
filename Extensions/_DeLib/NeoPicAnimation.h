#pragma once

#include "Animation.h"
#include "NeoPicTexture.h"

// The host supplies texture lookup and event delivery. The playback clock,
// frame selection, hotspot resolution and tint composition are shared.
class NeoPicAnimation {
    bool paused = false;
    int speed = Animation_MaxSpeed;
    double accumulated = 0;

    template<class Lookup>
    static void ResolveHotSpot(const Animation& animation, const AnimationFrameData* frame,
                               Lookup& lookup) {
        if (!frame || frame->pHotSpot->typeID == HotSpotPos::CUSTOM) return;
        const auto image = lookup(frame->file, animation.GetAnimationInfo()->updateCur);
        if (!image) return;
        const auto size = image->GetSize();
        frame->pHotSpot->Resolve(size.width, size.height);
    }

public:
    // Hold the animation through callbacks that may stop or replace it.
    std::shared_ptr<Animation> pA;

    bool AnimationValid() const { return pA != nullptr; }
    bool GetPauseState() const { return paused; }
    void PauseAnimation() { paused = true; }
    void ResumeAnimation() { paused = false; }
    int GetSpeed() const { return speed; }
    void SetSpeed(int value) { speed = (std::max)(value, Animation_MinSpeed); }

    void ResetPlayback() {
        accumulated = 0;
        pA.reset();
    }

    template<class Lookup>
    void Start(const JsonData& data, Lookup&& lookup) {
        auto animation = std::make_shared<Animation>(data);
        accumulated = 0;
        pA = animation;
        ResolveHotSpot(*animation, animation->GetCurrentFrame(), lookup);
    }

    template<class Lookup, class Finish>
    std::shared_ptr<Animation> Advance(Lookup&& lookup, Finish&& finish) {
        auto animation = pA;
        if (!animation) return {};
        auto resolveNext = [&] {
            ResolveHotSpot(*animation, animation->GetNextFrame(), lookup);
        };
        ResolveHotSpot(*animation, animation->GetPreviousFrame(), lookup);
        if (animation != pA) return {};
        resolveNext();
        if (animation != pA) return {};
        if (paused) return animation;

        accumulated += static_cast<double>(speed) * animation->GetAnimationInfo()->speed
            / (Animation_MaxSpeed * Animation_MaxSpeed);
        while (accumulated >= 1.0) {
            accumulated -= 1.0;
            animation->UpdateFrame(resolveNext, finish);
            if (animation != pA) return {};
        }
        return animation;
    }

    struct Style {
        std::uint8_t alpha;
        std::uint32_t rgb;
        float scaleX, scaleY, angle;
        int hotX, hotY;
    };

    static Style Compose(const AnimationFrameData& frame, int alpha, std::uint32_t rgb,
                         const AnimationFrameData::Scale& scale) {
        // Back/elastic easing can overshoot. Narrow from an integer to keep
        // the same byte semantics on every host even outside [0, 255].
        const auto opacity = Animation_MaxAlpha - std::int64_t{frame.alpha};
        return {
            static_cast<std::uint8_t>(alpha * opacity / Animation_MaxAlpha),
            AnimationFrameData::RGBCoef(rgb).MulRGBCoef(frame.pRGBCoef->rgbCoef),
            static_cast<float>(frame.pScale->x * scale.x),
            static_cast<float>(frame.pScale->y * scale.y),
            frame.angle, static_cast<int>(frame.pHotSpot->x), static_cast<int>(frame.pHotSpot->y)
        };
    }
};
