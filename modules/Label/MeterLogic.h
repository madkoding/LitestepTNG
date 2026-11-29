// The arithmetic of a label's meter (<Prefix>Meter): reading a number out of a text, keeping
// the last samples, and turning them into the points of a bar, a graph or a ring.
// Standard library only: tools\tests\meter_logic_test.cpp builds it with g++ or zig.
#if !defined(METERLOGIC_H)
#define METERLOGIC_H

#include <cstddef>
#include <string>
#include <vector>

namespace MeterLogic {
    // The first number in a text: "13", "CPU 13%", "7,5 GB", "-3.25". A comma or a point
    // followed by a digit is the decimal mark. False when the text has no digit.
    bool ParseNumber(const std::wstring& text, double* value);

    // Where `value` falls between min and max, 0..1 (clamped). max <= min gives 0.
    double Fraction(double value, double min, double max);

    // The last `capacity` fractions, oldest first.
    class History {
    public:
        explicit History(size_t capacity);

        void Push(double fraction);
        size_t Capacity() const { return mCapacity; }
        const std::vector<double>& Samples() const { return mSamples; }
        // The newest fraction, or 0 with no samples.
        double Latest() const;

    private:
        size_t mCapacity;
        std::vector<double> mSamples;
    };

    struct Point {
        float x, y;
    };

    // The line of a graph in a box `width` x `height` whose top left corner is 0,0. The
    // newest sample is on the right edge and each older one is one step to its left, a step
    // being width / (capacity - 1): the line grows from the right until the history is
    // full, then scrolls. A fraction of 1 is the top (y = 0), 0 the bottom (y = height).
    // No points with no samples; one sample gives a short flat line (two points), so there
    // is something to draw from the first second.
    std::vector<Point> GraphPoints(const History& history, float width, float height);

    // The end of a ring's arc that starts at the top (12 o'clock) and runs clockwise for
    // `fraction` of the circle. centre cx, cy; radius r.
    Point ArcEnd(float cx, float cy, float r, double fraction);

    enum class Direction { Right, Left, Up, Down };

    struct Box {
        float left, top, right, bottom;
    };

    // The filled part of a bar that covers `fraction` of `box`, growing in `direction`
    // (Right = from the left edge towards the right).
    Box BarFill(const Box& box, double fraction, Direction direction);
}

#endif // METERLOGIC_H
