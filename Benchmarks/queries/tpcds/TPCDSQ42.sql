SELECT dt.d_year,
    tpcds_item.i_category_id,
    tpcds_item.i_category,
    SUM(ss_ext_sales_price)
FROM tpcds_date_dim dt,
    tpcds_store_sales,
    tpcds_item
WHERE  dt.d_date_sk = tpcds_store_sales.ss_sold_date_sk
    AND tpcds_store_sales.ss_item_sk =  tpcds_item.i_item_sk
    AND tpcds_item.i_manager_id = 1
    AND dt.d_moy = 12
    AND dt.d_year = 2000
GROUP BY dt.d_year, 
           tpcds_item.i_category_id, 
           tpcds_item.i_category
ORDER BY SUM(ss_ext_sales_price) DESC, 
          dt.d_year, 
           tpcds_item.i_category_id, 
           tpcds_item.i_category
LIMIT 100