USE booking;

-- Preserve the meaning of the existing ledger entries by appending the new value.
ALTER TABLE wallet_transactions
    MODIFY COLUMN type ENUM('PAYMENT', 'REFUND', 'TOPUP', 'WITHDRAW') NOT NULL;

-- Sweeper index for scanning expired PENDING bookings without full table scans.
SET @has_sweeper_idx = (SELECT COUNT(*) FROM INFORMATION_SCHEMA.STATISTICS
                        WHERE TABLE_SCHEMA = DATABASE()
                          AND TABLE_NAME = 'bookings'
                          AND INDEX_NAME = 'idx_bookings_sweeper');
SET @ddl = IF(@has_sweeper_idx = 0,
    'CREATE INDEX idx_bookings_sweeper ON bookings(status, expires_at)',
    'SELECT 1');
PREPARE stmt FROM @ddl;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
