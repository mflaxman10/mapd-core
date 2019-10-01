SELECT dt.d_year,
    tpcds_item.i_brand_id         brand_id,
    tpcds_item.i_brand            brand,
    SUM(ss_ext_sales_price) ext_price
FROM tpcds_date_dim dt,
    tpcds_store_sales,
    tpcds_item
WHERE  dt.d_date_sk = tpcds_store_sales.ss_sold_date_sk
    AND tpcds_store_sales.ss_item_sk =  tpcds_item.i_item_sk
    AND tpcds_item.i_manager_id = 1
    AND dt.d_moy = 11
    AND dt.d_year = 1999
GROUP BY  dt.d_year, 
           tpcds_item.i_brand, 
           tpcds_item.i_brand_id
ORDER BY  dt.d_year, 
          ext_price DESC, 
          brand_id
LIMIT 100