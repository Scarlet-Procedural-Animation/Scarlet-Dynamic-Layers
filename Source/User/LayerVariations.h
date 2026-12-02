#pragma once

namespace DynamicLayers
{

namespace LayerVariations
{

// Toggle layer sub-variant. Pass a normal layer type as BaseLayerType (example: LayerToggleable<LayerMono<...>>)
template<class BaseLayerType>
class LayerToggleable : public BaseLayerType
{
public:
    LayerToggleable(const BaseLayerType& base_layer, bool default_enabled = true) : 
        BaseLayerType(base_layer), enabled(default_enabled) {}
    virtual ~LayerToggleable() override {}

protected:
    // Is this layer enabled
    bool enabled;

public:
    // Is this layer enabled
    bool getEnabled() const { return enabled; }

    // Updates layer's value to a new one
    void setEnabled(bool new_enabled)
    {
        if (enabled == new_enabled) return;
        
        enabled = new_enabled;
        this->stack->onEnabledChanged(this->order_index, new_enabled);
    }
};

// Toggle layer sub-variant. Pass a normal layer type as BaseLayerType (example: LayerBlendable<LayerMono<...>>)
template<class BaseLayerType>
class LayerBlendable : public LayerToggleable<BaseLayerType>
{
public:
    LayerBlendable(const BaseLayerType& base_layer, FLOAT default_blend_factor = 1.0f, bool default_enabled = true) : 
        LayerToggleable<BaseLayerType>(base_layer, default_enabled), blendFactor(default_blend_factor) {}
    virtual ~LayerBlendable() override {}

protected:
    // Opacity of this layer
    FLOAT blendFactor;

public:
    // Opacity of this layer
    float getBlendFactor() const { return blendFactor; }

    // Updates layer's value to a new one
    void setBlendFactor(FLOAT new_blend_factor)
    {
        if (blendFactor == new_blend_factor) return;
        
        FLOAT old_blend_factor = blendFactor;
        blendFactor = new_blend_factor;
        this->stack->onBlendFactorChanged(this->order_index, old_blend_factor, new_blend_factor);
    }
};

} // namespace LayerVariations

} // namespace DynamicLayers