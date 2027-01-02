package basemod.interfaces; public interface MaxHPChangeSubscriber extends ISubscriber { int receiveMaxHPChange(int n); default int receiveMapHPChange(int n) { return receiveMaxHPChange(n); } }
