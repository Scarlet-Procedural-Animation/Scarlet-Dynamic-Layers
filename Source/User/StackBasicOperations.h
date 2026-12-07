#pragma once

#include "Defines.h"
#include "StackVariations.h"
#include "Operations.h"

#include <algorithm>
#include <vector>

namespace DynamicLayers
{

enum class BlendBasicOperations : char
{
    Override,
    Add,
    Multiply
};

namespace gtc // General Type Cores namespace
{

// Abstract class for all 
template<typename TOutValue, template <class, class, class> class TLayer, class TDerivedClass>
class StackBasicOperationsCore : public sb::StackMultiOperation<TOutValue, BlendBasicOperations, TLayer, TDerivedClass>
{
public:
    using Base = sb::StackBase<TOutValue, BlendBasicOperations, TLayer, TDerivedClass>;
    using Super = sb::StackMultiOperation<TOutValue, BlendBasicOperations, TLayer, TDerivedClass>;

    using LayerBlendType = BlendBasicOperations;

public:
    StackBasicOperationsCore() {}
    virtual ~StackBasicOperationsCore() = 0 {}
};

} // namespace gtc

template<typename TOutValue, template <class, class, class> class TLayer>
class StackBasicOperations final : public gtc::StackBasicOperationsCore<TOutValue, TLayer, StackBasicOperations<TOutValue, TLayer>>
{
public:
    using Base = sb::StackBase<TOutValue, BlendBasicOperations, TLayer, StackBasicOperations<TOutValue, TLayer>>;
    using Core = gtc::StackBasicOperationsCore<TOutValue, TLayer, StackBasicOperations<TOutValue, TLayer>>;
    using Super = sb::StackMultiOperation<TOutValue, BlendBasicOperations, TLayer, StackBasicOperations<TOutValue, TLayer>>;

    using LayerBlendType = typename Core::LayerBlendType;
    using ValueType = typename Base::ValueType;

public:
    StackBasicOperations() 
    {  
        zeroCached = Operations::zero<TOutValue>();
    }
    virtual ~StackBasicOperations() override {}

protected:
    TOutValue zeroCached;

    // Order index of the top most Override-type layer. All calculations are started from this index
    size_t topOverrideLayerOrderIndex = 0;

public:
    virtual INT addLayer(const typename Base::LayerType& layer) override
    {
        INT id = Super::addLayer(layer);
        size_t order_index = this->layers[id].getOrderIndex();

        if (order_index < topOverrideLayerOrderIndex)
            topOverrideLayerOrderIndex++;

        else if (layer.getType() == LayerBlendType::Override)
            topOverrideLayerOrderIndex = std::max(topOverrideLayerOrderIndex, order_index);

        return id;
    }

    virtual void removeLayer(INT layer_id) override
    {
        Super::removeLayer(layer_id);

        // Find top override layer from scrath
        // Not sure if optimization is possible / worth it
        if (this->size() > 0)
            this->topOverrideLayerOrderIndex = findTopOverrideLayer(this->size() - 1);
        else
            this->topOverrideLayerOrderIndex = 0;

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
    }

public:
    // Returns resulting stack value
    const TOutValue& getValue()
    {
        if (this->size() == 0)
            return zeroCached;

        if (this->shouldRecalculate)
            recalculate();
        return this->valueCache[this->size() - 1];
    }

protected:
    // Recalculates stack's value cache
    void recalculate()
    {
        size_t start = std::max(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);

        if (start < this->size())
            for (size_t i = start; i < this->size(); i++)
            {
                size_t layer_id = static_cast<size_t>(this->stackOrder[i]);
                if (i == 0)
                {
                    this->valueCache[i] = this->layers[layer_id].getValue();
                }

                else
                {
                    TOutValue layer_value = this->layers[layer_id].getValue();
                    LayerBlendType type = this->layers[layer_id].getType();

                    if (type == LayerBlendType::Override) { this->valueCache[i] = layer_value; }
                    else if (type == LayerBlendType::Add)
                    {
                        this->valueCache[i] = Operations::add<TOutValue, TOutValue, TOutValue>(this->valueCache[i - 1], layer_value);
                    }
                    else // LayerBlendType::Multiply
                    {
                        this->valueCache[i] = Operations::multiply<TOutValue, TOutValue, TOutValue>(this->valueCache[i - 1], layer_value);
                    }
                }
            }

        this->shouldRecalculate = false;
        this->lowestChangedOrderIndex = this->size();
    }

// Friendly interface for TLayer to call
public:

    // NOTE : all notify functions except onValueChanged are called AFTER the change is applied
    // onValueChanged, however is called BEFORE the change to the value is applied
    // This is to allow passing of old_value by reference (avoiding copying)
    // Remember: onValueChanged is not supposed to perform a full stack recalculation!

    // Called by TLayer when it's value is changed
    void onValueChanged(size_t order_index, const TOutValue& old_value, const TOutValue& new_value)
    {
        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index);
    }

    // Called by TLayer when it's type is changed
    void onTypeChanged(size_t order_index, LayerBlendType old_type, LayerBlendType new_type)
    {
        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index);

        if (order_index == this->topOverrideLayerOrderIndex && new_type != LayerBlendType::Override)
        {
            if (order_index > 0)
                this->topOverrideLayerOrderIndex = findTopOverrideLayer(order_index - 1);
            else
                this->topOverrideLayerOrderIndex = 0;

            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }
            
        else if (new_type == LayerBlendType::Override)
            this->topOverrideLayerOrderIndex = std::max(this->topOverrideLayerOrderIndex, order_index);
    }

    // Called by TLayer when it's priority is changed
    void onPriorityChanged(size_t order_index, INT old_priority, INT new_priority)
    {
        INT layer_id = this->stackOrder[order_index];
        INT priority = this->layers[layer_id].getPriority();

        this->sinkLayerInOrder(layer_id, priority, order_index);
        this->raiseLayerInOrder(layer_id, priority, this->layers[layer_id].getOrderIndex());

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, std::min(order_index, this->layers[layer_id].getOrderIndex()));
    
        this->topOverrideLayerOrderIndex = findTopOverrideLayer(this->size() - 1);
    }

protected:
    // Finds the highest override layer that stands below top_search_index
    size_t findTopOverrideLayer(size_t top_search_index)
    {
        size_t i = top_search_index;
        while (i > 0)
        {
            if (this->layers[this->stackOrder[i]].getType() == LayerBlendType::Override)
                return i;
            i--;
        }

        return 0;
    }
};


template<typename TOutValue, template <class, class, class> class TLayer>
class StackBasicOperationsToggleable final : public gtc::StackBasicOperationsCore<TOutValue, TLayer, StackBasicOperationsToggleable<TOutValue, TLayer>>
{
public:
    using Base = sb::StackBase<TOutValue, BlendBasicOperations, TLayer, StackBasicOperationsToggleable<TOutValue, TLayer>>;
    using Core = gtc::StackBasicOperationsCore<TOutValue, TLayer, StackBasicOperationsToggleable<TOutValue, TLayer>>;
    using Super = sb::StackMultiOperation<TOutValue, BlendBasicOperations, TLayer, StackBasicOperationsToggleable<TOutValue, TLayer>>;

    using LayerBlendType = typename Core::LayerBlendType;
    using ValueType = typename Base::ValueType;

public:
    StackBasicOperationsToggleable() 
    {  
        zeroCached = Operations::zero<TOutValue>();
    }
    virtual ~StackBasicOperationsToggleable() override {}

protected:
    TOutValue zeroCached;

    // Order index of the top most Override-type layer. All calculations are started from this index
    size_t topOverrideLayerOrderIndex = 0;

    // Order index of the first enabled layer in the stack
    size_t firstEnabledLayer = 0;

public:
    virtual INT addLayer(const typename Base::LayerType& layer) override
    {
        INT id = Super::addLayer(layer);
        size_t order_index = this->layers[id].getOrderIndex();

        if (order_index < this->topOverrideLayerOrderIndex)
            this->topOverrideLayerOrderIndex++;

        if (order_index < firstEnabledLayer)
        {
            if (layer.getEnabled())
                firstEnabledLayer = order_index;
            else
                firstEnabledLayer++;
        }

        if (layer.getType() == LayerBlendType::Override && layer.getEnabled())
        {
            this->topOverrideLayerOrderIndex = std::max(topOverrideLayerOrderIndex, order_index);
            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }

        return id;
    }

    virtual void removeLayer(INT layer_id) override
    {
        Super::removeLayer(layer_id);

        // Find top override layer from scrath
        // Not sure if optimization is possible / worth it
        if (this->size() > 0)
        {
            this->topOverrideLayerOrderIndex = findTopOverrideLayer(this->size() - 1);
            this->firstEnabledLayer = findFirstEnabledLayer();
        }
        else
        {
            this->topOverrideLayerOrderIndex = 0;
            this->firstEnabledLayer = this->size();
        }

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->firstEnabledLayer);
    }

public:
    // Returns resulting stack value
    const TOutValue& getValue()
    {
        if (this->size() == 0 || firstEnabledLayer == this->size())
            return zeroCached;
        if (this->shouldRecalculate)
            recalculate();
        return this->valueCache[this->size() - 1];
    }

// Friendly interface for TLayer to call
public:

    // NOTE : all notify functions except onValueChanged are called AFTER the change is applied
    // onValueChanged, however is called BEFORE the change to the value is applied
    // This is to allow passing of old_value by reference (avoiding copying)
    // Remember: onValueChanged is not supposed to perform a full stack recalculation!

    // Called by TLayer when it's value is changed
    void onValueChanged(size_t order_index, const TOutValue& old_value, const TOutValue& new_value)
    {
        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index);
    }

    // Called by TLayer when it's type is changed
    void onTypeChanged(size_t order_index, LayerBlendType old_type, LayerBlendType new_type)
    {
        INT layer_id = this->stackOrder[order_index];

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index);

        if (order_index == this->topOverrideLayerOrderIndex && new_type != LayerBlendType::Override)
        {
            if (order_index > 0)
                this->topOverrideLayerOrderIndex = findTopOverrideLayer(order_index - 1);
            else
                this->topOverrideLayerOrderIndex = 0;

            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }
            
        else if (new_type == LayerBlendType::Override && this->layers[layer_id].getEnabled())
            this->topOverrideLayerOrderIndex = std::max(this->topOverrideLayerOrderIndex, order_index);
    }

    // Called by TLayer when it's priority is changed
    void onPriorityChanged(size_t order_index, INT old_priority, INT new_priority)
    {
        INT layer_id = this->stackOrder[order_index];
        INT priority = this->layers[layer_id].getPriority();

        this->sinkLayerInOrder(layer_id, priority, order_index);
        this->raiseLayerInOrder(layer_id, priority, this->layers[layer_id].getOrderIndex());

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, std::min(order_index, this->layers[layer_id].getOrderIndex()));
    
        this->topOverrideLayerOrderIndex = findTopOverrideLayer(this->size() - 1);
        this->firstEnabledLayer = findFirstEnabledLayer();
    }

    // Called by TLayer when it's Enabled status is changed
    void onEnabledChanged(size_t order_index, bool new_enabled)
    {
        INT layer_id = this->stackOrder[order_index];
        LayerBlendType type = this->layers[layer_id].getType();

        // Handling first enabled layer
        if (new_enabled) // Enabling a layer (handling the case when this layer applies earlier then the previous first)
            this->firstEnabledLayer = std::min(this->firstEnabledLayer, order_index);

        else if (order_index == this->firstEnabledLayer) // Disabling the first enabled layer
        {
            size_t i = order_index + 1;
            while(i < this->size() && this->layers[this->stackOrder[i]].getEnabled() == false)
                i++;
            this->firstEnabledLayer = i; // If no layer is enabled, firstEnabledLayer = this->size()
        }

        // Handling top override layer
        if (new_enabled && type == LayerBlendType::Override)
            this->topOverrideLayerOrderIndex = std::max(this->topOverrideLayerOrderIndex, order_index);

        else if (order_index == this->topOverrideLayerOrderIndex) // Disabling top override, topOverrideLayerOrderIndex is always LayerBlendType::Override
        {
            if (order_index > 0)
                this->topOverrideLayerOrderIndex = findTopOverrideLayer(order_index - 1);
            else
                this->topOverrideLayerOrderIndex = 0;

            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, firstEnabledLayer); 
    }  

protected:
    // Recalculates stack's value cache
    void recalculate()
    {
        size_t start = std::max(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        start = std::max(start, this->firstEnabledLayer);

        if (start < this->size())
        {
            for (size_t i = start; i < this->size(); i++)
            {
                size_t layer_id = static_cast<size_t>(this->stackOrder[i]);
                if (this->layers[layer_id].getEnabled())
                {
                    if (i == this->firstEnabledLayer)
                    {
                        this->valueCache[i] = this->layers[layer_id].getValue();
                    }

                    else
                    {
                        TOutValue layer_value = this->layers[layer_id].getValue();
                        LayerBlendType type = this->layers[layer_id].getType();

                        if (type == LayerBlendType::Override) { this->valueCache[i] = layer_value; }
                        else if (type == LayerBlendType::Add)
                        {
                            this->valueCache[i] = Operations::add<TOutValue, TOutValue, TOutValue>(this->valueCache[i - 1], layer_value);
                        }
                        else // LayerBlendType::Multiply
                        {
                            this->valueCache[i] = Operations::multiply<TOutValue, TOutValue, TOutValue>(this->valueCache[i - 1], layer_value);
                        }
                    }
                }
                else 
                {
                    if (i == 0)
                        this->valueCache[i] = zeroCached;
                    else
                        this->valueCache[i] = this->valueCache[i - 1];
                }
            }
        }

        this->shouldRecalculate = false;
        this->lowestChangedOrderIndex = this->size();
    }

protected:
    // Finds the highest override layer that stands below top_search_index
    size_t findTopOverrideLayer(size_t top_search_index)
    {
        size_t i = top_search_index;
        while (i > 0)
        {
            if (this->layers[this->stackOrder[i]].getType() == LayerBlendType::Override 
                && this->layers[this->stackOrder[i]].getEnabled())
                return i;
            i--;
        }

        return 0;
    }

    // Finds the first enabled layer
    size_t findFirstEnabledLayer()
    {
        size_t i = 0;
        while (i < this->size())
        {
            if (this->layers[this->stackOrder[i]].getEnabled())
                return i;
            i++;
        }

        return this->size();
    }
};



template<typename TOutValue, template <class, class, class> class TLayer>
class StackBasicOperationsBlendable final : public gtc::StackBasicOperationsCore<TOutValue, TLayer, StackBasicOperationsBlendable<TOutValue, TLayer>>
{
public:
    using Base = sb::StackBase<TOutValue, BlendBasicOperations, TLayer, StackBasicOperationsBlendable<TOutValue, TLayer>>;
    using Core = gtc::StackBasicOperationsCore<TOutValue, TLayer, StackBasicOperationsBlendable<TOutValue, TLayer>>;
    using Super = sb::StackMultiOperation<TOutValue, BlendBasicOperations, TLayer, StackBasicOperationsBlendable<TOutValue, TLayer>>;

    using LayerBlendType = typename Core::LayerBlendType;
    using ValueType = typename Base::ValueType;

public:
    StackBasicOperationsBlendable() 
    {  
        zeroCached = Operations::zero<TOutValue>();
    }
    virtual ~StackBasicOperationsBlendable() override {}

protected:
    TOutValue zeroCached;

    // Order index of the top most Override-type layer. All calculations are started from this index
    size_t topOverrideLayerOrderIndex = 0;

    // Order index of the first enabled layer in the stack
    size_t firstEnabledLayer = 0;

public:
    virtual INT addLayer(const typename Base::LayerType& layer) override
    {
        INT id = Super::addLayer(layer);
        size_t order_index = this->layers[id].getOrderIndex();

        if (order_index < this->topOverrideLayerOrderIndex)
            this->topOverrideLayerOrderIndex++;

        if (order_index < this->firstEnabledLayer)
        {
            if (layer.getEnabled())
                this->firstEnabledLayer = order_index;
            else
                this->firstEnabledLayer++;
                
            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->firstEnabledLayer);
        }

        if (layer.getType() == LayerBlendType::Override 
            && layer.getEnabled() 
            && layer.getBlendFactor() == 1.f)
        {
            this->topOverrideLayerOrderIndex = std::max(this->topOverrideLayerOrderIndex, order_index);
            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }

        return id;
    }

    virtual void removeLayer(INT layer_id) override
    {
        Super::removeLayer(layer_id);

        // Find top override layer from scrath
        // Not sure if optimization is possible / worth it
        if (this->size() > 0)
        {
            this->topOverrideLayerOrderIndex = findTopOverrideLayer(this->size() - 1);
            this->firstEnabledLayer = findFirstEnabledLayer();
        }
        else
        {
            this->topOverrideLayerOrderIndex = 0;
            this->firstEnabledLayer = this->size();
        }

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->firstEnabledLayer);
    }

public:
    // Returns resulting stack value
    const TOutValue& getValue()
    {
        if (this->size() == 0 || this->firstEnabledLayer == this->size())
            return zeroCached;
        if (this->shouldRecalculate)
            this->recalculate();
        return this->valueCache[this->size() - 1];
    }

// Friendly interface for TLayer to call
public:

    // NOTE : all notify functions except onValueChanged are called AFTER the change is applied
    // onValueChanged, however is called BEFORE the change to the value is applied
    // This is to allow passing of old_value by reference (avoiding copying)
    // Remember: onValueChanged is not supposed to perform a full stack recalculation!

    // Called by TLayer when it's Enabled status is changed
    void onValueChanged(size_t order_index, const TOutValue& old_value, const TOutValue& new_value)
    {
        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index);
    }

    // Called by TLayer when it's type is changed
    void onTypeChanged(size_t order_index, LayerBlendType old_type, LayerBlendType new_type)
    {
        INT layer_id = this->stackOrder[order_index];

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index);

        if (order_index == this->topOverrideLayerOrderIndex && new_type != LayerBlendType::Override)
        {
            if (order_index > 0)
                this->topOverrideLayerOrderIndex = findTopOverrideLayer(order_index - 1);
            else
                this->topOverrideLayerOrderIndex = 0;

            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }
            
        else if (new_type == LayerBlendType::Override && this->layers[layer_id].getEnabled() && this->layers[layer_id].getBlendFactor() == 1.f)
            this->topOverrideLayerOrderIndex = std::max(this->topOverrideLayerOrderIndex, order_index);
    }

    // Called by TLayer when it's priority is changed
    void onPriorityChanged(size_t order_index, INT old_priority, INT new_priority)
    {
        INT layer_id = this->stackOrder[order_index];
        INT priority = this->layers[layer_id].getPriority();

        sinkLayerInOrder(layer_id, priority, order_index);
        raiseLayerInOrder(layer_id, priority, this->layers[layer_id].getOrderIndex());

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, std::min(order_index, this->layers[layer_id].getOrderIndex()));
    
        this->topOverrideLayerOrderIndex = findTopOverrideLayer(this->size() - 1);
        this->firstEnabledLayer = findFirstEnabledLayer();
    }

    // Called by TLayer when it's Enabled status is changed
    void onEnabledChanged(size_t order_index, bool new_enabled)
    {
        INT layer_id = this->stackOrder[order_index];
        LayerBlendType type = this->layers[layer_id].getType();

        // Handling first enabled layer
        if (new_enabled) // Enabling a layer (handling the case when this layer applies earlier then the previous first)
            this->firstEnabledLayer = std::min(this->firstEnabledLayer, order_index);

        else if (order_index == this->firstEnabledLayer) // Disabling the first enabled layer
        {
            size_t i = order_index + 1;
            while(i < this->size() && this->layers[this->stackOrder[i]].getEnabled() == false)
                i++;
            this->firstEnabledLayer = i; // If no layer is enabled, firstEnabledLayer = this->size()
        }

        // Handling top override layer
        if (new_enabled && type == LayerBlendType::Override && this->layers[layer_id].getBlendFactor() == 1.f)
            this->topOverrideLayerOrderIndex = std::max(this->topOverrideLayerOrderIndex, order_index);

        // Disabling top override, topOverrideLayerOrderIndex is always LayerBlendType::Override
        if (!new_enabled && order_index == this->topOverrideLayerOrderIndex) 
        {
            if (order_index > 0)
                this->topOverrideLayerOrderIndex = findTopOverrideLayer(order_index - 1);
            else
                this->topOverrideLayerOrderIndex = 0;

            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->firstEnabledLayer); 
    }      

    // Called by TLayer when it's Enabled status is changed
    void onBlendFactorChanged(size_t order_index, FLOAT old_blend_factor, FLOAT new_blend_factor)
    {
        INT layer_id = this->stackOrder[order_index];
        LayerBlendType type = this->layers[layer_id].getType();

        this->shouldRecalculate = true;
        this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, order_index); 

        if (order_index == this->topOverrideLayerOrderIndex && new_blend_factor != 1.f)
        {
            if (order_index > 0)
                this->topOverrideLayerOrderIndex = findTopOverrideLayer(order_index - 1);
            else 
                this->topOverrideLayerOrderIndex = 0;

            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }

        if (order_index > this->topOverrideLayerOrderIndex 
            && type == BlendBasicOperations::Override 
            && this->layers[layer_id].getEnabled()
            && this->layers[layer_id].getBlendFactor() == 1.f)
        {
            this->topOverrideLayerOrderIndex = order_index;
            this->lowestChangedOrderIndex = std::min(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        }
    }  

protected:
    // Recalculates stack's value cache
    void recalculate()
    {
        size_t start = std::max(this->lowestChangedOrderIndex, this->topOverrideLayerOrderIndex);
        start = std::max(start, firstEnabledLayer);

        if (start < this->size())
            for (size_t i = start; i < this->size(); i++)
            {
                size_t layer_id = static_cast<size_t>(this->stackOrder[i]);
                if (this->layers[layer_id].getEnabled())
                {
                    if (i == firstEnabledLayer)
                    {
                        this->valueCache[i] = this->layers[layer_id].getValue();

                        // Blending
                        this->valueCache[i] = Operations::interpolate<TOutValue, TOutValue, TOutValue, FLOAT> (
                            zeroCached, this->valueCache[i], this->layers[layer_id].getBlendFactor()
                        );
                    }

                    else
                    {
                        TOutValue layer_value = this->layers[layer_id].getValue();
                        LayerBlendType type = this->layers[layer_id].getType();

                        if (type == LayerBlendType::Override) { this->valueCache[i] = layer_value; }
                        else if (type == LayerBlendType::Add)
                        {
                            this->valueCache[i] = Operations::add<TOutValue, TOutValue, TOutValue>(this->valueCache[i - 1], layer_value);
                        }
                        else // LayerBlendType::Multiply
                        {
                            this->valueCache[i] = Operations::multiply<TOutValue, TOutValue, TOutValue>(this->valueCache[i - 1], layer_value);
                        }

                        // Blending
                        this->valueCache[i] = Operations::interpolate<TOutValue, TOutValue, TOutValue, FLOAT> (
                            this->valueCache[i - 1], this->valueCache[i], this->layers[layer_id].getBlendFactor()
                        );
                    }
                }
                else 
                {
                    if (i == 0)
                        this->valueCache[i] = zeroCached;
                    else
                        this->valueCache[i] = this->valueCache[i - 1];
                }
            }

        this->shouldRecalculate = false;
        this->lowestChangedOrderIndex = this->size();
    }

protected:
    // Finds the highest override layer that stands below top_search_index
    size_t findTopOverrideLayer(size_t top_search_index)
    {
        size_t i = top_search_index;
        while (i > 0)
        {
            if (this->layers[this->stackOrder[i]].getType() == LayerBlendType::Override
                && this->layers[this->stackOrder[i]].getEnabled()
                && this->layers[this->stackOrder[i]].getBlendFactor() == 1.f)
                return i;
            i--;
        }

        return 0;
    }

    // Finds the first enabled layer
    size_t findFirstEnabledLayer()
    {
        size_t i = 0;
        while (i < this->size())
        {
            if (this->layers[this->stackOrder[i]].getEnabled())
                return i;
            i++;
        }

        return this->size();
    }
};

} // namespace DynamicLayers