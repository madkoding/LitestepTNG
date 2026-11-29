/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *  StateRender.hpp
 *  The nModules Project
 *
 *  Manages states, renders the window background.
 *  
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
#pragma once

#include "IStateRender.hpp"
#include "State.hpp"
#include "StateWindowData.hpp"
#include "ShadowWindow.hpp"
#include "Easing.h"
#include <d2d1_1.h>
#include "../Utilities/EnumArray.hpp"
#include <list>

template <class StateEnum>
class StateRender : public IStateRender
{
public:
    EnumArray<State, StateEnum> mStates;

    struct StateInitData
    {
        StateInitData()
        {
            priority = 0;
            prefix = L"";
            base = StateEnum::Base;
        }

        std::list<StateEnum> dependencies;
        State::Settings defaults;
        int priority;
        LPCTSTR prefix;
        StateEnum base;
    };

    typedef EnumArray<StateInitData, StateEnum> InitData;

private:
    int mDeviceRefCount;
    EnumArray<std::list<StateEnum>, StateEnum> mDependentStates;
    EnumArray<std::list<StateEnum>, StateEnum> mStateDependencies;

    // <Prefix>TransitionDuration (ms, default 0 = a state change is instant) and
    // <Prefix>TransitionEasing (default EaseOut): the window fades from the look of the
    // state it leaves to the look of the state it enters.
    int mTransitionMs = 0;
    Easing::Type mTransitionEasing = Easing::Type::EaseOut;

    static LONGLONG Ticks()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return now.QuadPart;
    }

    static LONGLONG TicksPerSecond()
    {
        static LONGLONG frequency = 0;
        if (frequency == 0)
        {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            frequency = f.QuadPart;
        }
        return frequency;
    }

    /// <summary>
    /// How far the cross-fade is, 0..1, not eased.
    /// </summary>
    float RawProgress(StateWindowData<StateEnum> *data)
    {
        double seconds = double(Ticks() - data->transitionStart) / double(TicksPerSecond());
        double progress = seconds * 1000.0 / double(mTransitionMs);
        return progress < 0.0 ? 0.0f : progress > 1.0 ? 1.0f : float(progress);
    }

    /// <summary>
    /// Called when currentState has just changed from `from`.
    /// </summary>
    void BeginTransition(StateWindowData<StateEnum> *data, StateEnum from, Window *window)
    {
        if (mTransitionMs <= 0 || from == data->currentState)
        {
            return;
        }

        LONGLONG start = Ticks();
        if (data->inTransition && data->transitionFrom == data->currentState)
        {
            // Turned back half way (the mouse left before the fade in ended): go back
            // from where the fade is, not from the full look of the state.
            float done = RawProgress(data);
            start -= LONGLONG(double(1.0f - done) * mTransitionMs / 1000.0 * TicksPerSecond());
        }
        data->transitionFrom = from;
        data->transitionStart = start;
        data->inTransition = true;
        window->SetStateTransitioning(true);
    }

    /// <summary>
    /// True while a cross-fade runs; progress is then the eased weight of the new state.
    /// Ends the cross-fade when its time is over.
    /// </summary>
    bool TransitionProgress(StateWindowData<StateEnum> *data, float *progress)
    {
        if (!data->inTransition)
        {
            return false;
        }
        float raw = RawProgress(data);
        if (raw >= 1.0f || mTransitionMs <= 0)
        {
            data->inTransition = false;
            data->window->SetStateTransitioning(false);
            return false;
        }
        float eased = Easing::Transform(raw, mTransitionEasing);
        *progress = eased < 0.0f ? 0.0f : eased > 1.0f ? 1.0f : eased;
        return true;
    }

    static void PushOpacity(ID2D1RenderTarget *renderTarget, float opacity)
    {
        renderTarget->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr,
            D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), nullptr);
    }

    /// <summary>
    /// Draws old * (1 - progress) + new * progress: a true mix of the two looks, so two
    /// states that look the same stay exactly as they are during the fade. (Drawing the
    /// new look over the old one, each at its share, lets the background through at the
    /// middle of the fade: a translucent bar dimmed and text lost a quarter of its
    /// strength.) The two are added inside a group that starts empty, and the group is
    /// then laid over what is already there.
    /// </summary>
    template <typename PaintOld, typename PaintNew>
    static void CrossFade(ID2D1RenderTarget *renderTarget, float progress, PaintOld paintOld, PaintNew paintNew)
    {
        ID2D1DeviceContext *context = nullptr;
        renderTarget->QueryInterface(&context);
        if (!context)
        {
            // No way to add: the plain version.
            PushOpacity(renderTarget, 1.0f - progress);
            paintOld();
            renderTarget->PopLayer();
            PushOpacity(renderTarget, progress);
            paintNew();
            renderTarget->PopLayer();
            return;
        }

        // Just below 1: Direct2D turns a layer of opacity 1 into a plain clip, and the
        // sum must not be made on top of the parent's drawing.
        PushOpacity(renderTarget, 0.999f);
        PushOpacity(renderTarget, 1.0f - progress);
        paintOld();
        renderTarget->PopLayer();
        context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_ADD);
        PushOpacity(renderTarget, progress);
        context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
        paintNew();
        context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_ADD);
        renderTarget->PopLayer();
        context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
        renderTarget->PopLayer();
        context->Release();
    }

public:
    /// <summary>
    /// Constructor.
    /// </summary>
    StateRender()
    {
        mDeviceRefCount = 0;
    }

public:
    /// <summary>
    /// Activates the specified state.
    /// </summary>
    void ActivateState(StateEnum state, Window *window)
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(window->GetWindowData());

        if (!data->active[state])
        {
            data->active[state] = true;

            for (StateEnum state : mDependentStates[state])
            {
                bool shouldActivate = true;
                for (StateEnum state : mStateDependencies[state])
                {
                    if (!data->active[state])
                    {
                        shouldActivate = false;
                        break;
                    }
                }

                if (shouldActivate)
                {
                    ActivateState(state, window);
                }
            }

            if (data->currentState < state)
            {
                StateEnum from = data->currentState;
                data->currentState = state;
                BeginTransition(data, from, window);
                window->Repaint();
            }
        }
    }
    

    /// <summary>
    /// Clears the specified state.
    /// </summary>
    void ClearState(StateEnum state, Window *window)
    {
        ASSERT(state != StateEnum::Base);

        StateWindowData<StateEnum> *data;
        data = decltype(data)(window->GetWindowData());

        if (data->active[state])
        {
            data->active[state] = false;

            if (state == data->currentState)
            {
                StateEnum from = data->currentState;
                for (; !data->active[data->currentState] && data->currentState != StateEnum::Base; EnumDecrement(data->currentState));
                BeginTransition(data, from, window);
                window->Repaint();
            }
            
            for (StateEnum state : mDependentStates[state])
            {
                ClearState(state, window);
            }
        }
    }
    

    /// <summary>
    /// Toggles the specified state.
    /// </summary>
    void ToggleState(StateEnum state, Window *window)
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(window->GetWindowData());
        if (data->active[state])
        {
            ClearState(state, window);
        }
        else
        {
            ActivateState(state, window);
        }
    }
    

    /// <summary>
    /// Toggles the specified state.
    /// </summary>
    bool IsStateActive(StateEnum state, Window *window)
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(window->GetWindowData());
        return data->active[state];
    }

    
    /// <summary>
    /// 
    /// </summary>
    State *GetState(LPCTSTR name)
    {
        for (State &state : mStates)
        {
          if (_wcsicmp(name, state.mName) == 0)
            {
                return &state;
            }
        }
        return nullptr;
    }


    void Load(Settings *baseSettings) {
      const InitData initData;
      Load(initData, baseSettings);
    }
    

    void Load(const InitData & initData, Settings *baseSettings)
    {
        mTransitionMs = baseSettings->GetInt(L"TransitionDuration", 0);
        WCHAR easing[32];
        baseSettings->GetString(L"TransitionEasing", easing, _countof(easing), L"EaseOut");
        mTransitionEasing = Easing::EasingFromString(*easing ? easing : L"EaseOut");

        for (StateEnum state = StateEnum::Base; state != StateEnum::Count; EnumIncrement(state))
        {
            Settings *stateSettings = baseSettings->CreateChild(initData[state].prefix);
            if (state != StateEnum::Base)
            {
                stateSettings->AppendGroup(mStates[initData[state].base].settings);
            }
            mStateDependencies[state] = initData[state].dependencies;
            for (StateEnum depState : mStateDependencies[state])
            {
                mDependentStates[depState].push_back(state);
            }
            mStates[state].Load(&initData[state].defaults, stateSettings, initData[state].prefix);
        }
    }

    
    void GetDesiredSize(int maxWidth, int maxHeight, LPSIZE size, Window *window) override
    {
        mStates[StateEnum::Base].GetDesiredSize(maxWidth, maxHeight, size, window);
    }


    void SetTextOffsets(float left, float top, float right, float bottom) override
    {
        for (State &state : mStates)
        {
            state.SetTextOffsets(left, top, right, bottom);
        }
    }


    /// <summary>
    /// 
    /// </summary>
    IStateWindowData *CreateWindowData(Window * window) override
    {
        StateWindowData<StateEnum> *data = new StateWindowData<StateEnum>();
        data->window = window;
        return data;
    }

    
    /// <summary>
    /// Paints the currently active state to the specified render target, using
    /// the specified window data.
    /// </summary>
    void Paint(ID2D1RenderTarget* renderTarget, IStateWindowData *windowData) override
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(windowData);

        float progress;
        if (TransitionProgress(data, &progress))
        {
            CrossFade(renderTarget, progress,
                [&] { mStates[data->transitionFrom].Paint(renderTarget, &data->data[data->transitionFrom]); },
                [&] { mStates[data->currentState].Paint(renderTarget, &data->data[data->currentState]); });
            return;
        }

        mStates[data->currentState].Paint(renderTarget, &data->data[data->currentState]);
    }

    
    /// <summary>
    /// Paints the currently active state to the specified render target, using
    /// the specified window data.
    /// </summary>
    void PaintText(ID2D1RenderTarget* renderTarget, IStateWindowData *windowData) override
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(windowData);

        float progress;
        if (TransitionProgress(data, &progress))
        {
            CrossFade(renderTarget, progress,
                [&] { mStates[data->transitionFrom].PaintText(renderTarget, &data->data[data->transitionFrom], data->window); },
                [&] { mStates[data->currentState].PaintText(renderTarget, &data->data[data->currentState], data->window); });
            return;
        }

        mStates[data->currentState].PaintText(renderTarget, &data->data[data->currentState], data->window);
    }

    
    /// <summary>
    /// Updates the window data based on the given window position.
    /// </summary>
    void UpdatePosition(D2D1_RECT_F parentPosition, IStateWindowData *windowData) override
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(windowData);
        
        for (StateEnum state = StateEnum::Base; state != StateEnum::Count; EnumIncrement(state))
        {
            mStates[state].UpdatePosition(parentPosition, &data->data[state]);
        }
    }


    void DiscardDeviceResources() override
    {
        if (--mDeviceRefCount == 0)
        {
            for (State &state : mStates)
            {
                state.DiscardDeviceResources();
            }
        }
    }


    HRESULT ReCreateDeviceResources(ID2D1RenderTarget* renderTarget) override
    {
        ASSERT(renderTarget != nullptr);
        HRESULT hr = S_OK;

        if (mDeviceRefCount == 0)
        {
            for (State &state : mStates)
            {
                RETURNONFAIL(hr, state.ReCreateDeviceResources(renderTarget));
            }
        }
        
        // The resources are already created, or we succeeded.
        ++mDeviceRefCount;

        return hr;
    }


    bool UpdateDWMColor(ARGB newColor, ID2D1RenderTarget* renderTarget) override
    {
        bool ret = false;

        for (State &state : mStates)
        {
            ret = state.UpdateDWMColor(newColor, renderTarget) || ret;
        }

        return ret;
    }

    void GetShadowShape(IStateWindowData *windowData, ShadowShape &shape, float scale) override
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(windowData);
        const State::WindowData &state = data->data[data->currentState];
        shape.layers = state.shadowLayers;
        shape.rect = state.drawingArea.rect;
        shape.radii = state.effectiveCornerRadii;
        shape.mask = mStates[data->currentState].GetShadowMask(&state, scale);
    }

    void UpdateText(IStateWindowData *windowData) override
    {
        StateWindowData<StateEnum> *data;
        data = decltype(data)(windowData);
        
        for (StateEnum state = StateEnum::Base; state != StateEnum::Count; EnumIncrement(state))
        {
            SAFERELEASE(data->data[state].textLayout);
            data->data[state].textShadowCache.Reset();
        }
    }
};
