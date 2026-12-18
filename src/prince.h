// Reads a backup of the "Prince" (پرنس) shop program: its zip file, or the SQL Server .bak inside it.
// Nothing else is needed on the computer: the zip is unpacked and the database pages are read here.
#pragma once
#include "core.h"

struct PrinceProduct {
    ws name;
    i64 price = 0;                 // rial
    std::vector<ws> codes;
};
struct PrinceLine {                // one row of a customer's account
    SYSTEMTIME t{};
    bool payment = false;          // lowers the debt (payment, returned goods...)
    ws name;
    i64 price = 0;                 // rial, per item (or the whole amount when qty is 1)
    int qty = 1;
};
struct PrincePerson {
    ws name;
    i64 balance = 0;               // rial; > 0: the customer owes the shop
    std::vector<PrinceLine> lines; // what is still open on the account, oldest first
};
struct PrinceData {
    std::vector<PrinceProduct> products;
    std::vector<PrincePerson> people;
    int barcodes = 0;
    ws error;                      // set when reading failed
};

// progress (0..100) is updated while reading, from any thread.
bool readPrince(const ws& path, PrinceData& out, volatile LONG* progress);
