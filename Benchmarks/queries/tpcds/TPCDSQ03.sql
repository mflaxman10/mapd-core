SELECT dt.d_year,
    tpcds_item.i_brand_id          brand_id,
    tpcds_item.i_brand             brand,
    SUM(ss_ext_discount_amt) sum_agg
FROM tpcds_date_dim dt,
    tpcds_store_sales,
    tpcds_item
WHERE  dt.d_date_sk = tpcds_store_sales.ss_sold_date_sk
    AND tpcds_store_sales.ss_item_sk =  tpcds_item.i_item_sk
    AND tpcds_item.i_manufact_id = 427
    AND dt.d_moy = 11
GROUP BY dt.d_year, 
           tpcds_item.i_brand, 
           tpcds_item.i_brand_id
ORDER BY dt.d_year, 
          sum_agg DESC, 
          brand_id
LIMIT 100