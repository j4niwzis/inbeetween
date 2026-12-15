// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.atlas;
import std;
export import inbetween.topology;

export namespace ib::atlas {
using geo::Vector;
enum class Bone { pelvis, femur, tibia, patella, foot };
enum class Side { midline, left, right };
struct Part {
  Bone bone;
  Side side;
  bool operator==(const Part&) const = default;
};
struct Landmark {};
struct Pair {
  geo::Id<Landmark> id;
  Vector source, target;
};
struct Correspondence {
  Part source, target;
  std::vector<Pair> landmarks;
};
struct Error {
  double rms, maximum;
  geo::Id<Landmark> worst;
};

struct Registration {
  Part part;
  geo::Frame transform;
  Error fit;
  double second_to_first;
};

// Source and target points have already been converted to metres.
Error measure(const geo::Frame& transform, const std::vector<Pair>& points);
Registration align(const Correspondence& input);

// Local material coordinates stretch only along the line between joint sockets.
struct Attachment {
  Part part;
  double fraction;
  Vector offset;
};
class Segment {
  Part part_;
  Vector proximal_, axis_;
  double length_;

 public:
  Segment(Part part, Vector proximal, Vector distal)
      : part_(part), proximal_(proximal), axis_(distal - proximal), length_(geo::norm(axis_)) {
    if ((part.bone != Bone::femur && part.bone != Bone::tibia) || part.side == Side::midline ||
        !std::isfinite(length_) || length_ <= 0)
      throw std::invalid_argument("Invalid limb segment");
    axis_ = axis_ * (1. / length_);
  }

  double length() const { return length_; }
  Part part() const { return part_; }
  Vector proximal() const { return proximal_; }
  Vector distal() const { return proximal_ + axis_ * length_; }
  Segment resized(double length) const {
    if (!std::isfinite(length) || length <= 0)
      throw std::invalid_argument("Invalid segment length");
    auto result = *this;
    result.length_ = length;
    return result;
  }
  Attachment bind(Vector point) const {
    if (!geo::finite(point))
      throw std::invalid_argument("Invalid attachment");
    auto v = point - proximal_;
    double along = geo::dot(v, axis_);
    return {part_, along / length_, v - axis_ * along};
  }
  Vector resolve(Attachment a) const {
    if (a.part != part_ || !std::isfinite(a.fraction) || !geo::finite(a.offset))
      throw std::invalid_argument("Invalid attachment for segment");
    return proximal_ + axis_ * (length_ * a.fraction) + a.offset;
  }
};
struct Lengths {
  double femur, tibia;
};
struct Leg {
  Segment femur, tibia;
  void validate() const {
    if (femur.part().bone != Bone::femur || tibia.part().bone != Bone::tibia || femur.part().side != tibia.part().side)
      throw std::invalid_argument("Inconsistent leg");
  }
  Leg resized(Lengths lengths) const {
    validate();
    return {femur.resized(lengths.femur), tibia.resized(lengths.tibia)};
  }
};
} // namespace ib::atlas
