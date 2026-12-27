// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "calc/Protection.h"

namespace tbh::calc {

// The two dimensional states are deliberately independent. None of these
// values is inferred from the tubing diameter shrink ratio.
struct LabelTextDimensions {
    std::optional<double> printWidthMm, printHeightMm;
    bool printWidthEstimated = true, printHeightEstimated = true;
    std::optional<double> installedWidthMm, installedHeightMm;
};

enum class LabelFitState { Unknown, Estimated, Fits, OutsideBounds, Fails };
struct LabelFitCheck {
    LabelFitState state = LabelFitState::Unknown;
    std::optional<double> requiredMm, availableMm;
};

struct LabelGeometry {
    LocalDiameter substrate; // round estimate/measurement under label, excludes marker
    std::optional<double> usablePerimeterMm;
    bool perimeterEstimated = false, perimeterUpperBound = false;
    std::optional<double> overMarkerMaximumMm, installationMaximumMm;
    std::optional<double> endAContactMm, endBContactMm;
    bool envelopeEstimated = false;
};

struct LabelCoverLengths {
    double targetMm = 0, minimumCutMm = 0;
    std::optional<double> installedMinimumMm, installedMaximumMm;
    bool conditional = false;
    bool insufficientCut = false;
    bool stockTooShort = false;
};

// Metadata is optional and backward compatible. A measured substrate OD is
// explicitly uniform round OD over the footprint; perimeter alone supplies no
// circular OD. The over-marker/path/end measurements override their own state.
LabelGeometry labelGeometry(const LayoutAccessory &label, const ProtectionStack &stack,
                            double labelLengthMm, double coverUpperMm);
LabelTextDimensions labelTextDimensions(const QJsonObject &info);
LabelFitCheck labelCircumferenceCheck(const LabelTextDimensions &text, const LabelGeometry &geometry);
LabelFitCheck markerPrintHeightCheck(const QJsonObject &record, const LabelTextDimensions &text);
LabelFitCheck markerPrintWidthCheck(const QJsonObject &record, const LabelTextDimensions &text);
LabelFitCheck markerDiameterCheck(const QJsonObject &record, const LabelGeometry &geometry);
LabelCoverLengths labelCoverLengths(const QJsonObject &record, double targetMm, const QJsonObject &info);

// Returns a localized reason; empty means documented conservative sizing
// checks pass, still subject to process verification. Bounds not met are not
// proof of exact physical failure.
QString labelClearCoverFit(const QJsonObject &record, const LabelGeometry &geometry, const QJsonObject &info, bool planningOnly = false);
const QJsonObject *recommendedMarker(const Library &library, const LabelGeometry &geometry,
                                    const LabelTextDimensions &text, const QString &preferredColor = {});
const QJsonObject *recommendedClearCover(const Library &library, const LabelGeometry &geometry,
                                        const QJsonObject &info, double targetMm);

const QJsonObject *recommendedClearCover(const Library &library, const LayoutAccessory &label,
                                        const ProtectionStack &stack, double labelLengthMm, double targetMm,
                                        double branchLengthMm, bool planningOnly = false);

struct LabelAnchor {
    QString connectorId, nodeId;
    std::vector<QString> route; // prefix segments, ends at A or B of label segment
    bool fromNodeB = false;
    double datumOffsetMm = 0; // datum to referenced layout endpoint, added to path
    double gapMm = 0;
};
// Only unique simple paths are offered. Existing stored routes are validated,
// not re-selected if topology changes.
std::vector<LabelAnchor> labelAnchors(const Harness &harness, const LayoutSegment &segment);
std::optional<LabelAnchor> storedLabelAnchor(const LayoutAccessory &label);
void storeLabelAnchor(LayoutAccessory &label, const std::optional<LabelAnchor> &anchor);
std::optional<double> labelAnchorCenter(const Harness &harness, const LayoutSegment &segment,
                                       const LabelAnchor &anchor, double labelLengthMm);
std::optional<double> labelAnchorGap(const Harness &harness, const LayoutSegment &segment,
                                    const LabelAnchor &anchor, double centerMm, double labelLengthMm);
}
