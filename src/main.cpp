#include <Arduino.h>
#include "DpiWebControl.h"
#include "OtaUpdate.h"

const int SCROLL_A = 12;
const int SCROLL_B = 13;
const int LEFT_CLICK_OUT = 17;
const int RIGHT_CLICK_OUT = 1;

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

// Relative-change scrolling. A real swipe transfers contact: at least one
// pad loses signal while another pad gains signal. A lift is loss-only and
// touching back down is gain-only, so neither can produce a scroll step.
const int SCROLL_DELTA_NOISE = 25;
const int SCROLL_TRANSFER_MIN = 60;
const float SCROLL_MIN_ROW_DISTANCE = 0.12f;
const float SCROLL_STEP_DISTANCE = 0.75f;
const unsigned long SCROLL_GESTURE_TIMEOUT_MS = 140;

const bool PRINT_PAD_VALUES = false;
const unsigned long PRINT_INTERVAL_MS = 150;

bool scrollTracking = false;
int scrollSide = 0;
float scrollMovement = 0.0f;
int scrollDirection = 0;
unsigned long lastScrollTransferAt = 0;
bool previousTouchValid = false;
int activeClick = 0;

struct TouchReading
{
    int left[5];
    int right[5];
};

TouchReading previousTouchReading;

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

bool getSideMotionTransfer(const TouchReading &reading,
                           int side,
                           float &movement,
                           int &transferScore)
{
    long gainTotal = 0;
    long lossTotal = 0;
    long gainMoment = 0;
    long lossMoment = 0;

    for (int i = 0; i < 5; i++)
    {
        int current = (side == 1) ? reading.left[i] : reading.right[i];
        int previous = (side == 1)
            ? previousTouchReading.left[i]
            : previousTouchReading.right[i];
        int delta = current - previous;

        if (delta > SCROLL_DELTA_NOISE)
        {
            int gain = delta - SCROLL_DELTA_NOISE;
            gainTotal += gain;
            gainMoment += (long)gain * i;
        }
        else if (delta < -SCROLL_DELTA_NOISE)
        {
            int loss = -delta - SCROLL_DELTA_NOISE;
            lossTotal += loss;
            lossMoment += (long)loss * i;
        }
    }

    // Movement requires both a meaningful gain and a meaningful loss.
    // A finger lifting has only losses; touching down has only gains.
    if (gainTotal < SCROLL_TRANSFER_MIN ||
        lossTotal < SCROLL_TRANSFER_MIN)
    {
        movement = 0.0f;
        transferScore = 0;
        return false;
    }

    float gainPosition = (float)gainMoment / (float)gainTotal;
    float lossPosition = (float)lossMoment / (float)lossTotal;
    movement = gainPosition - lossPosition;

    if (fabsf(movement) < SCROLL_MIN_ROW_DISTANCE)
    {
        transferScore = 0;
        return false;
    }

    transferScore =
        (int)(min(gainTotal, lossTotal) * fabsf(movement));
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
    beginOtaUpdate();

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
    handleOtaUpdate();

    TouchReading reading;
    readTouchPads(reading);
    printTouchPads(reading);

    unsigned long scrollNow = millis();

    if (!previousTouchValid)
    {
        previousTouchReading = reading;
        previousTouchValid = true;
    }
    else
    {
        float leftMovement = 0.0f;
        float rightMovement = 0.0f;
        int leftScore = 0;
        int rightScore = 0;

        bool leftTransfer = getSideMotionTransfer(
            reading, 1, leftMovement, leftScore);
        bool rightTransfer = getSideMotionTransfer(
            reading, 2, rightMovement, rightScore);

        if (!scrollTracking)
        {
            if (leftTransfer || rightTransfer)
            {
                float startingMovement;

                if (rightTransfer &&
                    (!leftTransfer || rightScore > leftScore))
                {
                    scrollSide = 2;
                    startingMovement = rightMovement;
                }
                else
                {
                    scrollSide = 1;
                    startingMovement = leftMovement;
                }

                scrollDirection = (startingMovement > 0.0f) ? 1 : -1;
                scrollMovement = startingMovement;
                scrollTracking = true;
                lastScrollTransferAt = scrollNow;
            }
        }
        else
        {
            bool activeTransfer =
                (scrollSide == 1) ? leftTransfer : rightTransfer;
            float activeMovement =
                (scrollSide == 1) ? leftMovement : rightMovement;

            if (activeTransfer)
            {
                int movementDirection =
                    (activeMovement > 0.0f) ? 1 : -1;

                if (movementDirection == scrollDirection)
                {
                    scrollMovement += activeMovement;
                    lastScrollTransferAt = scrollNow;
                }
            }

            if (scrollNow - lastScrollTransferAt >=
                SCROLL_GESTURE_TIMEOUT_MS)
            {
                scrollTracking = false;
                scrollSide = 0;
                scrollMovement = 0.0f;
                scrollDirection = 0;
            }
        }

        while (scrollMovement >= SCROLL_STEP_DISTANCE)
        {
            scrollForwardStep();
            scrollMovement -= SCROLL_STEP_DISTANCE;
        }

        while (scrollMovement <= -SCROLL_STEP_DISTANCE)
        {
            scrollBackwardStep();
            scrollMovement += SCROLL_STEP_DISTANCE;
        }

        // Update only after both columns have been compared with the same
        // previous sample.
        previousTouchReading = reading;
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
