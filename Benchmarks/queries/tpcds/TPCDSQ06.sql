SELECT a.ca_state state,
       COUNT(*)   cnt
FROM tpcds_customer_address a,
       tpcds_customer c,
       tpcds_store_sales s,
       tpcds_date_dim d,
       tpcds_item i
WHERE  a.ca_address_sk = c.c_current_addr_sk
       AND c.c_customer_sk = s.ss_customer_sk
       AND s.ss_sold_date_sk = d.d_date_sk
       AND s.ss_item_sk = i.i_item_sk
       AND d.d_month_seq = (SELECT DISTINCT ( d_month_seq )
       FROM tpcds_date_dim
       WHERE  d_year = 1998
              AND d_moy = 7)
       AND i.i_current_price > 1.2 * (SELECT AVG(j.i_current_price)
       FROM tpcds_item j
       WHERE  j.i_category = i.i_category)
GROUP BY a.ca_state
HAVING COUNT(*) >= 10
ORDER BY cnt
LIMIT 100