#include <Arduino.h>
#include "DpiWebControl.h"

const int SCROLL_A = 12;
const int SCROLL_B = 13;
const int LEFT_CLICK_OUT = 17;
const int RIGHT_CLICK_OUT = 18;

const int CLICK_BUTTON = 39;

const int rightPads[5] = {6, 5, 4, 3, 2};
const int leftPads[5]  = {7, 8, 9, 10, 11};

int leftBase[5];
int rightBase[5];

const int CLICK_ROWS = 4;
const int RIGHT_CLICK_THRESHOLD = 350;
const int RIGHT_CLICK_MARGIN = 150;
const int RIGHT_CLICK_RATIO = 125;

const int ENCODER_DELAY_MS = 8;
const unsigned long BUTTON_DEBOUNCE_MS = 25;

const float SCROLL_FILTER_ALPHA = 0.45f;
const float SCROLL_STEP_DISTANCE = 0.45f;
const float SCROLL_START_DISTANCE = 0.18f;
const float SCROLL_IDLE_ANCHOR_ALPHA = 0.06f;
const int SCROLL_NOISE_FLOOR = 100;
const int SCROLL_SIDE_THRESHOLD = 400;
const unsigned long SCROLL_RELEASE_MS = 180;
const unsigned long SCROLL_REARM_MS = 160;

const bool PRINT_PAD_VALUES = false;
const unsigned long PRINT_INTERVAL_MS = 150;

bool scrollTracking = false;
int scrollSide = 0;
float filteredScrollPosition = 0.0f;
float previousScrollPosition = 0.0f;
float scrollMovement = 0.0f;
int scrollDirection = 0;
float leftScrollAnchor = 0.0f;
float rightScrollAnchor = 0.0f;
bool leftAnchorValid = false;
bool rightAnchorValid = false;
unsigned long lastScrollMotionAt = 0;
unsigned long scrollRearmAt = 0;
int activeClick = 0;

struct TouchReading
{
    int left[5];
    int right[5];
};

// The mouse PCB is approximately 1.5 V. These outputs only pull
// a line low or release it; they never drive 3.3 V into the PCB.
void releasePin(int pin)
{
    pinMode(pin, INPUT);
}

void pullLow(int pin)
{
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
}

void setAB(bool aLow, bool bLow)
{
    if (aLow) pullLow(SCROLL_A);
    else releasePin(SCROLL_A);

    if (bLow) pullLow(SCROLL_B);
    else releasePin(SCROLL_B);

    delay(ENCODER_DELAY_MS);
}

void scrollForwardStep()
{
    setAB(false, false);
    setAB(false, true);
    setAB(true, true);
    setAB(true, false);
    setAB(false, false);
}

void scrollBackwardStep()
{
    setAB(false, false);
    setAB(true, false);
    setAB(true, true);
    setAB(false, true);
    setAB(false, false);
}

void pressLeft()    { pullLow(LEFT_CLICK_OUT); }
void releaseLeft()  { releasePin(LEFT_CLICK_OUT); }
void pressRight()   { pullLow(RIGHT_CLICK_OUT); }
void releaseRight() { releasePin(RIGHT_CLICK_OUT); }

void releaseAllClicks()
{
    releaseLeft();
    releaseRight();
    activeClick = 0;
}

void calibratePads()
{
    Serial.println();
    Serial.println("Calibrating - do not touch the mouse...");

    for (int i = 0; i < 5; i++)
    {
        long totalL = 0;
        long totalR = 0;

        for (int sample = 0; sample < 150; sample++)
        {
            totalL += touchRead(leftPads[i]);
            totalR += touchRead(rightPads[i]);
            delay(5);
        }

        leftBase[i] = totalL / 150;
        rightBase[i] = totalR / 150;
    }

    Serial.println("Calibration complete");
    for (int i = 0; i < 5; i++)
    {
        Serial.print("Row ");
        Serial.print(i + 1);
        Serial.print(" L=");
        Serial.print(leftBase[i]);
        Serial.print(" R=");
        Serial.println(rightBase[i]);
    }
    Serial.println();
}

void readTouchPads(TouchReading &reading)
{
    for (int i = 0; i < 5; i++)
    {
        reading.left[i] = touchRead(leftPads[i]) - leftBase[i];
        reading.right[i] = touchRead(rightPads[i]) - rightBase[i];

        if (reading.left[i] < 0) reading.left[i] = 0;
        if (reading.right[i] < 0) reading.right[i] = 0;
    }
}

void printTouchPads(const TouchReading &reading)
{
    static unsigned long lastPrint = 0;
    unsigned long now = millis();

    if (!PRINT_PAD_VALUES || now - lastPrint < PRINT_INTERVAL_MS)
        return;

    lastPrint = now;
    Serial.print("L: ");
    for (int i = 0; i < 5; i++)
    {
        Serial.print(reading.left[i]);
        Serial.print(i == 4 ? "   " : " ");
    }

    Serial.print("R: ");
    for (int i = 0; i < 5; i++)
    {
        Serial.print(reading.right[i]);
        Serial.print(i == 4 ? "" : " ");
    }
    Serial.println();
}

bool getSideScrollPosition(const TouchReading &reading,
                           int side,
                           float &position,
                           int &peakStrength)
{
    long weightedTotal = 0;
    long totalStrength = 0;
    peakStrength = 0;

    for (int i = 0; i < 5; i++)
    {
        int strength = (side == 1) ? reading.left[i] : reading.right[i];
        if (strength > peakStrength)
            peakStrength = strength;

        int usefulStrength = strength - SCROLL_NOISE_FLOOR;
        if (usefulStrength < 0)
            usefulStrength = 0;

        weightedTotal += (long)usefulStrength * (i + 1);
        totalStrength += usefulStrength;
    }

    if (peakStrength < SCROLL_SIDE_THRESHOLD || totalStrength == 0)
        return false;

    position = (float)weightedTotal / (float)totalStrength;
    return true;
}

bool isClearRightClick(const TouchReading &reading,
                       int &leftStrength, int &rightStrength)
{
    leftStrength = 0;
    rightStrength = 0;

    for (int i = 0; i < CLICK_ROWS; i++)
    {
        if (reading.left[i] > leftStrength)
            leftStrength = reading.left[i];

        if (reading.right[i] > rightStrength)
            rightStrength = reading.right[i];
    }

    bool strongEnough =
        rightStrength >= RIGHT_CLICK_THRESHOLD;

    bool enoughDifference =
        rightStrength >= leftStrength + RIGHT_CLICK_MARGIN;

    bool enoughRatio =
        (long)rightStrength * 100 >= (long)leftStrength * RIGHT_CLICK_RATIO;

    return strongEnough && enoughDifference && enoughRatio;
}

void setup()
{
    Serial.begin(115200);
    delay(1000);

    releasePin(SCROLL_A);
    releasePin(SCROLL_B);
    releaseAllClicks();
    pinMode(CLICK_BUTTON, INPUT_PULLUP);

    beginDpiWebControl();

    Serial.println();
    Serial.println("========================================");
    Serial.println(" Magic Mouse - Apple-style click logic");
    Serial.println("========================================");
    Serial.println("Both/ambiguous = LEFT");
    Serial.println("Clear front-right only = RIGHT");

    calibratePads();
}

void loop()
{
    handleDpiWebControl();

    TouchReading reading;
    readTouchPads(reading);
    printTouchPads(reading);

    float leftPosition = 0.0f;
    float rightPosition = 0.0f;
    int leftPeak = 0;
    int rightPeak = 0;

    bool leftTouched = getSideScrollPosition(
        reading, 1, leftPosition, leftPeak);
    bool rightTouched = getSideScrollPosition(
        reading, 2, rightPosition, rightPeak);

    unsigned long scrollNow = millis();

    if (!scrollTracking)
    {
        if (leftTouched && !leftAnchorValid)
        {
            leftScrollAnchor = leftPosition;
            leftAnchorValid = true;
        }
        else if (!leftTouched)
        {
            leftAnchorValid = false;
        }

        if (rightTouched && !rightAnchorValid)
        {
            rightScrollAnchor = rightPosition;
            rightAnchorValid = true;
        }
        else if (!rightTouched)
        {
            rightAnchorValid = false;
        }

        float leftDistance = leftAnchorValid
            ? fabsf(leftPosition - leftScrollAnchor) : 0.0f;
        float rightDistance = rightAnchorValid
            ? fabsf(rightPosition - rightScrollAnchor) : 0.0f;

        if (scrollNow >= scrollRearmAt &&
            (leftDistance >= SCROLL_START_DISTANCE ||
             rightDistance >= SCROLL_START_DISTANCE))
        {
            float startingMovement = 0.0f;

            if (rightDistance > leftDistance)
            {
                scrollSide = 2;
                filteredScrollPosition = rightPosition;
                startingMovement = rightPosition - rightScrollAnchor;
                Serial.println("Scroll gesture: RIGHT");
            }
            else
            {
                scrollSide = 1;
                filteredScrollPosition = leftPosition;
                startingMovement = leftPosition - leftScrollAnchor;
                Serial.println("Scroll gesture: LEFT");
            }

            previousScrollPosition = filteredScrollPosition;
            scrollMovement = startingMovement;
            scrollDirection = (startingMovement > 0.0f) ? 1 : -1;
            scrollTracking = true;
            lastScrollMotionAt = scrollNow;
        }
        else
        {
            if (leftAnchorValid)
                leftScrollAnchor +=
                    (leftPosition - leftScrollAnchor) *
                    SCROLL_IDLE_ANCHOR_ALPHA;

            if (rightAnchorValid)
                rightScrollAnchor +=
                    (rightPosition - rightScrollAnchor) *
                    SCROLL_IDLE_ANCHOR_ALPHA;
        }
    }
    else
    {
        bool activeSideTouched = false;
        float activePosition = filteredScrollPosition;

        if (scrollSide == 1 && leftTouched)
        {
            activeSideTouched = true;
            activePosition = leftPosition;
        }
        else if (scrollSide == 2 && rightTouched)
        {
            activeSideTouched = true;
            activePosition = rightPosition;
        }

        if (activeSideTouched)
        {
            filteredScrollPosition +=
                (activePosition - filteredScrollPosition) *
                SCROLL_FILTER_ALPHA;

            float movement =
                filteredScrollPosition - previousScrollPosition;
            previousScrollPosition = filteredScrollPosition;

            if (fabsf(movement) > 0.015f)
            {
                int movementDirection = (movement > 0.0f) ? 1 : -1;

                if (scrollDirection == 0 ||
                    movementDirection == scrollDirection)
                {
                    scrollMovement += movement;
                    lastScrollMotionAt = scrollNow;
                }
            }

            while (scrollMovement >= SCROLL_STEP_DISTANCE)
            {
                Serial.println("Scroll FORWARD");
                scrollForwardStep();
                scrollMovement -= SCROLL_STEP_DISTANCE;
                scrollDirection = 1;
            }

            while (scrollMovement <= -SCROLL_STEP_DISTANCE)
            {
                Serial.println("Scroll BACKWARD");
                scrollBackwardStep();
                scrollMovement += SCROLL_STEP_DISTANCE;
                scrollDirection = -1;
            }

            if (scrollNow - lastScrollMotionAt >= SCROLL_RELEASE_MS)
            {
                Serial.println("Scroll gesture ended");
                scrollTracking = false;
                scrollSide = 0;
                scrollMovement = 0.0f;
                scrollDirection = 0;
                leftAnchorValid = false;
                rightAnchorValid = false;
                scrollRearmAt = scrollNow + SCROLL_REARM_MS;
            }
        }
        else
        {
            Serial.println("Scroll tracking ended");
            scrollTracking = false;
            scrollSide = 0;
            scrollMovement = 0.0f;
            scrollDirection = 0;
            leftAnchorValid = false;
            rightAnchorValid = false;
            scrollRearmAt = scrollNow + SCROLL_REARM_MS;
        }
    }

    static bool lastRawButton = HIGH;
    static bool stableButton = HIGH;
    static unsigned long changedAt = 0;

    unsigned long now = millis();
    bool rawButton = digitalRead(CLICK_BUTTON);

    if (rawButton != lastRawButton)
    {
        lastRawButton = rawButton;
        changedAt = now;
    }

    if (rawButton != stableButton &&
        now - changedAt >= BUTTON_DEBOUNCE_MS)
    {
        stableButton = rawButton;

        if (stableButton == LOW)
        {
            TouchReading clickReading;
            readTouchPads(clickReading);

            int leftStrength;
            int rightStrength;
            bool rightClick = isClearRightClick(
                clickReading, leftStrength, rightStrength);

            if (rightClick)
            {
                pressRight();
                activeClick = 2;
            }
            else
            {
                pressLeft();
                activeClick = 1;
            }
        }
        else
        {
            releaseAllClicks();
        }
    }

    delay(20);
}
