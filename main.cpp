#include "include/millis.h"
#include "include/lcd_driver.hpp"


#include <avr/pgmspace.h>
#include <avr/interrupt.h>
#include <string.h>  

#define LONG_MAX 2147483647L
#define LONG_MAX 2147483647L
/* Minimum and maximum values a `signed long int' can hold.
   (Same as `int').  */
#undef LONG_MIN
#define LONG_MIN (-LONG_MAX - 1L)
#undef LONG_MAX
#define LONG_MAX __LONG_MAX__

#define COMPANY_SHOW_DURATION 5000UL   // 5 seconds
#define BLINK_TOTAL_DURATION  10000UL  // 10 seconds

// Maximum number of companies you support
#define MAX_COMPANIES 5
#define MAX_CONSECUTIVE 3

enum State { SHOW_COMPANY, BLINK_MSGS };

// ========== Company class ==========
class Company {
private:
    int paid_amount;
    char company_name[30];
    const char** messages;
    size_t messages_length;
    size_t nextMsgIndex;

public:
    Company(int amount, const char* name, const char* msgs[], size_t msg_length)
      : paid_amount(amount),
        messages(msgs),
        messages_length(msg_length),
        nextMsgIndex(0)
    {
        // Copy company name safely
        strncpy(company_name, name, sizeof(company_name)-1);
        company_name[sizeof(company_name)-1] = '\0';
    }

    int getAmountPaid() const {
        return paid_amount;
    }

    const char* getCompanyName() const {
        return company_name;
    }

    const char* getNextMessage() {
        if (messages_length == 0) {
            return nullptr;
        }
        const char* msg = messages[nextMsgIndex];
        nextMsgIndex = (nextMsgIndex + 1) % messages_length;
        return msg;
    }

    size_t getNumMessages() const {
        return messages_length;
    }
};

// Assume companies[0] = CoolCars (weight = 5000), companies[1] = Burgers (weight = 1750)

// Global variables
static Company* companies[MAX_COMPANIES];
int companyCount = 0;

static unsigned long totalQuantum = 0;
static unsigned long scaledWeight[MAX_COMPANIES];
static unsigned long totalScaledWeight = 0;
static long currentCredits[MAX_COMPANIES];


static int lastPicked = -1;
static int consecutiveCount = 0;


unsigned long gcd_ul(unsigned long a, unsigned long b) {
    while (b != 0) {
        unsigned long r = a % b;
        a = b;
        b = r;
    }
    return a;
}

// ========== Scheduler Init (scaled SWRR) ==========
// ****** Smooth Weighted Round Robin (SWRR) algorithm **********
void initScheduler() {
    // 1) Read original weights
    unsigned long weights[MAX_COMPANIES];
    for (int i = 0; i < companyCount; i++) {
        weights[i] = (unsigned long)companies[i]->getAmountPaid();
    }

    // 2) Compute GCD of weights
    // Consider using a GCD-based scaling (divide all weights by their greatest common divisor) 
    // so that relative ratios are preserved but numbers are smaller and more manageable.

    unsigned long g = weights[0];
    for (int i = 1; i < companyCount; i++) {
        g = gcd_ul(g, weights[i]);
    }
    if (g == 0) g = 1;

    // 3) Scale weights
    totalScaledWeight = 0;
    for (int i = 0; i < companyCount; i++) {
        scaledWeight[i] = weights[i] / g;
        totalScaledWeight += scaledWeight[i];
        currentCredits[i] = 0;
    }
}

// ========== Max-Consecutive SWRR Picker ==========

int pickNextCompanyIndex_MaxConsecutiveSWRR() {
    // 1) Add credits
    for (int i = 0; i < companyCount; i++) {
        currentCredits[i] += (long)scaledWeight[i];
    }

    // 2) Find best by credit
    int best = 0;
    for (int i = 1; i < companyCount; i++) {
        if (currentCredits[i] > currentCredits[best]) {
            best = i;
        }
    }

    // 3) Enforce Max-Consecutive: if it is the same as last picked and over the Max-Consecutive
    if (best == lastPicked && consecutiveCount >= MAX_CONSECUTIVE) {
        int alt = -1;
        long altCredit = LONG_MIN;
        for (int i = 0; i < companyCount; i++) {
            if (i == lastPicked) continue;
            if (currentCredits[i] > altCredit) {
                alt = i;
                altCredit = currentCredits[i];
            }
        }
        if (alt >= 0) {
            best = alt;
        }
    }

    // 4) Serve / subtract
    long before = currentCredits[best];
    currentCredits[best] -= (long)totalScaledWeight;
    // Prevent wrap (if underflow)
    if (currentCredits[best] > before) {
        currentCredits[best] = 0;
    }

    // 5) Update consecutive tracking
    if (best == lastPicked) {
        consecutiveCount++;
    } else {
        lastPicked = best;
        consecutiveCount = 1;
    }    

    return best;
}

// ========== Main / Display Logic ==========
int main(void) {
  
  millis_init();
  sei();
  
  hd44780 hd;

  // Define companies
  const char* car_msgs[] = { "*Drive me crazy!*", "*30-day moneyback guarantee*" };
  Company coolCars(5000, "CoolCars LLC", car_msgs, 2);

  const char* pie_msgs[] = { "*Making people float*", "*They are hot and jammy*" };
  Company piePeople(2500, "Pie People", pie_msgs, 2);

  const char* wash_msgs[] = { "*Clean customers happy customer*" };
  Company washomania(4900, "Washomania", wash_msgs, 1);

  const char* holy_msgs[] = { "*free drinks included in menu*", "*3Burgermania! 2 for 59 SEK*", "*Badabim... Bada BURGER!*" };
  Company holyBurgers(1750, "Holy Burgers", holy_msgs, 3);

  const char* gmsgs[] = { "*No more excuses! Only GAINS!*", "*Pro Gymbono - 14 days free*" };
  Company gJames(6700, "Gymbo James", gmsgs, 2);

  // Register companies
  companies[0] = &coolCars;
  companies[1] = &piePeople;
  companies[2] = &washomania;
  companies[3] = &holyBurgers;
  companies[4] = &gJames;
  companyCount = 5;

  initScheduler();

  State state = SHOW_COMPANY;
  unsigned long stateStartTime = millis();
  unsigned long blinkStartTime = 0;

  int currentCompanyIndex = pickNextCompanyIndex_MaxConsecutiveSWRR();

  hd.clear();
  hd.write_text(companies[currentCompanyIndex]->getCompanyName());

  while (1) {
    unsigned long now = millis();

    switch (state) {
      case SHOW_COMPANY:
        if (now - stateStartTime >= COMPANY_SHOW_DURATION) {
          state = BLINK_MSGS;
          blinkStartTime = now;
          hd.clear();
        }
        break;

      case BLINK_MSGS: {
        unsigned long blinkElapsed = now - blinkStartTime;
        if (blinkElapsed < BLINK_TOTAL_DURATION) {
          const char* msg = companies[currentCompanyIndex]->getNextMessage();
          if (msg) {
            hd.blink_text(msg);
          }
        } else {
          // Done blinking current company: pick next         
          currentCompanyIndex = pickNextCompanyIndex_MaxConsecutiveSWRR();    
          
          state = SHOW_COMPANY;
          stateStartTime = now;

          hd.clear();
          hd.write_text(companies[currentCompanyIndex]->getCompanyName());
        }
        break;
      }
    }

    // Here: other non-blocking tasks can be run
  }

  return 0;
}

