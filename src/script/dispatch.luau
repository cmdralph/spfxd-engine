-- Calls one function of a script for each instance that is due. `next` moves on, skips what is off or gone and
-- ends with nil, so all of them take a single entry into Luau. After a change the test dispatch_is_current
-- fails and writes a new dispatch_code.h.
return function(batch, fn, dt)
	local self = batch.next
	while self do
		fn(self, dt)
		self = batch.next
	end
end
