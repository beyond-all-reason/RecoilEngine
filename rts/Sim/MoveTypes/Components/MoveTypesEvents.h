/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MOVE_TYPE_EVENTS_H__
#define MOVE_TYPE_EVENTS_H__

#include "System/float3.h"

class CUnit;
class CFeature;
class CGroundMoveType;

namespace MoveTypes {

struct FeatureCollisionEvent {
    CUnit* collider = nullptr;
    CFeature* collidee = nullptr;

    FeatureCollisionEvent() = default;
    FeatureCollisionEvent(CUnit* _collider, CFeature* _collidee)
    : collider(_collider)
    , collidee(_collidee)
    {}
};

struct FeatureCrushEvent {
    CUnit* collider = nullptr;
    CFeature* collidee = nullptr;
    float3 crushImpulse;

    FeatureCrushEvent() = default;
    FeatureCrushEvent(CUnit* _collider, CFeature* _collidee, float3 _crushImpulse)
    : collider(_collider)
    , collidee(_collidee)
    , crushImpulse(_crushImpulse)
    {}
};

struct FeatureMoveEvent {
    CUnit* collider = nullptr;
    CFeature* collidee = nullptr;
    float3 moveImpulse;

    FeatureMoveEvent() = default;
    FeatureMoveEvent(CUnit* _collider, CFeature* _collidee, float3 _moveImpulse)
    : collider(_collider)
    , collidee(_collidee)
    , moveImpulse(_moveImpulse)
    {}
};

struct UnitCollisionEvent {
    CUnit* collider = nullptr;
    CUnit* collidee = nullptr;

    UnitCollisionEvent() = default;
    UnitCollisionEvent(CUnit* _collider, CUnit* _collidee)
    : collider(_collider)
    , collidee(_collidee)
    {}
};

struct UnitCrushEvent {
    CUnit* collider = nullptr;
    CUnit* collidee = nullptr;
    float3 crushImpulse;

    UnitCrushEvent() = default;
    UnitCrushEvent(CUnit* _collider, CUnit* _collidee, float3 _crushImpulse)
    : collider(_collider)
    , collidee(_collidee)
    , crushImpulse(_crushImpulse)
    {}
};

struct UnitMovedEvent {
    CUnit* unit = nullptr;
    bool moved = false;
};

struct ChangeHeadingEvent {
    int unitId = -1;
    short deltaHeading = 0;
    bool changed = false;

    ChangeHeadingEvent() = default;
    ChangeHeadingEvent(int _unitId)
    : unitId(_unitId)
    {}
};

struct ChangeMainHeadingEvent {
    int unitId = -1;
    bool changed = false;

    ChangeMainHeadingEvent() = default;
    ChangeMainHeadingEvent(int _unitId)
    : unitId(_unitId)
    {}
};

int EventUnitId(const CUnit* unit);
CUnit* EventUnitById(int id);
int EventFeatureId(const CFeature* feature);
CFeature* EventFeatureById(int id);

template<class Archive>
void serialize(Archive& ar, FeatureCollisionEvent& event)
{
    int collider = EventUnitId(event.collider);
    int collidee = EventFeatureId(event.collidee);
    ar(collider, collidee);

    if constexpr (!Archive::is_saving::value) {
        event.collider = EventUnitById(collider);
        event.collidee = EventFeatureById(collidee);
    }
}

template<class Archive>
void serialize(Archive& ar, FeatureCrushEvent& event)
{
    int collider = EventUnitId(event.collider);
    int collidee = EventFeatureId(event.collidee);
    ar(collider, collidee, event.crushImpulse);

    if constexpr (!Archive::is_saving::value) {
        event.collider = EventUnitById(collider);
        event.collidee = EventFeatureById(collidee);
    }
}

template<class Archive>
void serialize(Archive& ar, FeatureMoveEvent& event)
{
    int collider = EventUnitId(event.collider);
    int collidee = EventFeatureId(event.collidee);
    ar(collider, collidee, event.moveImpulse);

    if constexpr (!Archive::is_saving::value) {
        event.collider = EventUnitById(collider);
        event.collidee = EventFeatureById(collidee);
    }
}

template<class Archive>
void serialize(Archive& ar, UnitCollisionEvent& event)
{
    int collider = EventUnitId(event.collider);
    int collidee = EventUnitId(event.collidee);
    ar(collider, collidee);

    if constexpr (!Archive::is_saving::value) {
        event.collider = EventUnitById(collider);
        event.collidee = EventUnitById(collidee);
    }
}

template<class Archive>
void serialize(Archive& ar, UnitCrushEvent& event)
{
    int collider = EventUnitId(event.collider);
    int collidee = EventUnitId(event.collidee);
    ar(collider, collidee, event.crushImpulse);

    if constexpr (!Archive::is_saving::value) {
        event.collider = EventUnitById(collider);
        event.collidee = EventUnitById(collidee);
    }
}

template<class Archive>
void serialize(Archive& ar, UnitMovedEvent& event)
{
    int unit = EventUnitId(event.unit);
    ar(unit, event.moved);

    if constexpr (!Archive::is_saving::value)
        event.unit = EventUnitById(unit);
}

template<class Archive>
void serialize(Archive& ar, ChangeHeadingEvent& event)
{
    ar(event.unitId, event.deltaHeading, event.changed);
}

template<class Archive>
void serialize(Archive& ar, ChangeMainHeadingEvent& event)
{
    ar(event.unitId, event.changed);
}

}

#endif