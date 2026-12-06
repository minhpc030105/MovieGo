USE booking;

-- Preserve the meaning of the existing ledger entries by appending the new value.
ALTER TABLE wallet_transactions
    MODIFY COLUMN type ENUM('PAYMENT', 'REFUND', 'TOPUP', 'WITHDRAW') NOT NULL;
