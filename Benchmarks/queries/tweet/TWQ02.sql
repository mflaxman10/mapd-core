select
  sender_id,
  count(*) val
from
  ##TAB##
group by
  sender_id
order by
  val desc
limit
  100
